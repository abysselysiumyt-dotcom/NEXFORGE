// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/rig_editor.hpp"

#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/scene/shape_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <tuple>
#include <unordered_map>

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;
using scene::Scene;

/// The shortest way to turn one direction into another. Both have length 1.
Quat turn_between(Vec3 from, Vec3 to) {
    const float along = dot(from, to);
    if (along < -0.9999F) {
        const Vec3 other =
            std::abs(from.x) < 0.8F ? Vec3{1.0F, 0.0F, 0.0F} : Vec3{0.0F, 1.0F, 0.0F};
        return axis_angle(cross(from, other), radians(180.0F));
    }
    const Vec3 axis = cross(from, to);
    return normalise(Quat{axis.x, axis.y, axis.z, 1.0F + along});
}

/// Mirrors at the middle of an object, where X is 0.
Vec3 flipped(Vec3 p) { return {-p.x, p.y, p.z}; }

std::string free_name(const Scene& scene, const std::vector<EntityId>& bones, std::string wanted) {
    const auto taken = [&](const std::string& name) {
        return std::ranges::any_of(bones,
                                   [&](EntityId id) { return scene.name(scene.find(id)) == name; });
    };
    // "Arm.L" becomes "Arm 2.L", and "Bone 2" becomes "Bone 3".
    std::string side;
    if (!other_side(wanted).empty()) {
        side = wanted.substr(wanted.size() - 2);
        wanted.resize(wanted.size() - 2);
    }
    const auto digits = wanted.find_last_not_of("0123456789");
    std::string stem = wanted;
    if (digits != std::string::npos && digits + 1 < wanted.size() && wanted[digits] == ' ') {
        stem = wanted.substr(0, digits);
    }
    std::string name = wanted + side;
    for (int number = 2; taken(name); ++number) {
        name = std::format("{} {}{}", stem, number, side);
    }
    return name;
}

} // namespace

std::string other_side(std::string_view name) {
    std::string result;
    if (name.size() > 2 && (name.ends_with(".L") || name.ends_with(".R"))) {
        result = name;
        result.back() = name.back() == 'L' ? 'R' : 'L';
    }
    return result;
}

void RigEditor::sync(const Document& document) {
    const Scene& scene = document.scene();
    const Entity selected = scene.find(document.selection());
    const EntityId before = object_;
    const EntityId last_bone = bone_;
    object_ = {};
    bone_ = {};
    bones_.clear();
    bound_ = false;
    if (selected != Entity{}) {
        const Entity owner = scene::owner_of(scene, selected);
        const scene::Components& components = scene.components(owner);
        if (components.shape || components.model || components.skin) {
            object_ = scene.id(owner);
        }
    }
    if (!object_.valid()) {
        surface_.reset();
        surface_of_ = {};
        stroke_.reset();
        return;
    }
    const Entity object = scene.find(object_);
    for (const Entity bone : scene::bones_below(scene, object)) {
        bones_.push_back(scene.id(bone));
    }
    const auto known = [this](EntityId id) {
        return std::ranges::find(bones_, id) != bones_.end();
    };
    const scene::Components& components = scene.components(object);
    bound_ = components.skin && components.skin->weights;
    if (object_ != before) {
        mode_ = Mode::Pose;
    }
    if (!bound_ || !components.skin->bend) {
        mode_ = Mode::Build;
    } else if (mode_ == Mode::Build) {
        mode_ = Mode::Pose;
    }
    if (known(document.selection())) {
        bone_ = document.selection();
    } else if (mode_ == Mode::Paint && object_ == before && known(last_bone)) {
        bone_ = last_bone; // Undo selects the object.
    } else if (mode_ == Mode::Paint && !bones_.empty()) {
        bone_ = bones_.front();
    }

    const scene::MeshRef mesh =
        components.shape ? scene::modeled(*components.shape) : scene::MeshRef{};
    const std::optional<AssetId> model =
        components.model ? std::optional(components.model->model) : std::nullopt;
    if (!surface_ || surface_of_.first != object_ || surface_of_.second.get() != mesh.get() ||
        surface_model_ != model) {
        surface_ = finder_(scene, object);
        surface_of_ = {object_, mesh};
        surface_model_ = model;
        neighbours_.reset();
        mirrored_.clear();
    }
}

Status RigEditor::need_object() const {
    return object_.valid() ? Status()
                           : make_error(ErrorCode::InvalidArgument,
                                        "Select a shape or a model first, to give it bones");
}

std::optional<std::uint32_t> RigEditor::weight_number(const Scene& scene) const {
    const Entity object = scene.find(object_);
    if (object == Entity{} || !scene.components(object).skin) {
        return std::nullopt;
    }
    const auto& bones = scene.components(object).skin->bones;
    const auto found = std::ranges::find(bones, bone_, &scene::SkinComponent::Bone::bone);
    return found == bones.end() ? std::nullopt
                                : std::optional(static_cast<std::uint32_t>(found - bones.begin()));
}

// --- Building

Status RigEditor::set_mode(Document& document, Mode mode) {
    NF_RETURN_IF_ERROR(need_object());
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    if (mode == mode_) {
        return {};
    }
    if (!bound_) {
        return make_error(ErrorCode::InvalidArgument, "{}",
                          bones_.empty() ? "Add some bones first"
                                         : "Connect the bones with the object first: Bind");
    }
    stroke_.reset();
    SceneEdit edit;
    scene::Components components = scene.components(object);
    scene::SkinComponent& skin = *components.skin;
    if (mode == Mode::Build) {
        for (const EntityId id : bones_) {
            if (scene.components(scene.find(id)).animation) {
                return make_error(ErrorCode::InvalidArgument,
                                  "'{}' is animated. Remove the keys of the bones before changing "
                                  "the skeleton",
                                  scene.name(scene.find(id)));
            }
        }
        skin.bend = false;
        edit.change.push_back({object_, scene.local(object), components});
        // Parents come first, and where they are at rest is known, too.
        std::unordered_map<EntityId, Mat4, scene::EntityIdHash> rest;
        for (const scene::SkinComponent::Bone& bone : skin.bones) {
            rest.emplace(bone.bone, bone.rest);
        }
        for (const EntityId id : bones_) {
            const Entity bone = scene.find(id);
            const auto own = rest.find(id);
            const Entity parent = scene.parent(bone);
            const auto above = rest.find(scene.id(parent));
            const Mat4 parent_place =
                above != rest.end() ? above->second : scene::matrix_between(scene, parent, object);
            const auto inverse = affine_inverse(parent_place);
            const auto local = own != rest.end() && inverse
                                   ? scene::decompose(*inverse * own->second)
                                   : std::nullopt;
            if (local) {
                edit.change.push_back({id, *local, scene.components(bone)});
            }
        }
        NF_RETURN_IF_ERROR(document.apply(edit, "Edit bones"));
    } else if (mode_ == Mode::Build) {
        // Bones may be new or gone. Weights of bones that are gone stay with the object.
        std::vector<std::optional<std::uint16_t>> now(skin.bones.size());
        std::vector<scene::SkinComponent::Bone> bones;
        for (const EntityId id : bones_) {
            const auto old = std::ranges::find(skin.bones, id, &scene::SkinComponent::Bone::bone);
            if (old != skin.bones.end()) {
                now[static_cast<std::size_t>(old - skin.bones.begin())] =
                    static_cast<std::uint16_t>(bones.size());
            }
            bones.push_back({id, scene::matrix_between(scene, scene.find(id), object)});
        }
        std::vector<geometry::PointWeights> weights;
        weights.reserve(skin.weights->size());
        for (const geometry::PointWeights& point : *skin.weights) {
            geometry::PointWeights& changed = weights.emplace_back();
            for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
                if (point.weights.at(k) > 0.0F && now[point.bones.at(k)]) {
                    changed.add(*now[point.bones.at(k)], point.weights.at(k));
                }
            }
            changed.tidy(changed.sum() > 0.0F && point.sum() > 0.999F);
        }
        skin.bones = std::move(bones);
        skin.weights = scene::WeightsRef(std::move(weights));
        skin.bend = true;
        edit.change.push_back({object_, scene.local(object), components});
        NF_RETURN_IF_ERROR(document.apply(edit, "Edit bones"));
    }
    mode_ = mode;
    sync(document);
    return {};
}

Status RigEditor::add_skeleton(Document& document, scene::Skeleton kind, int links) {
    NF_RETURN_IF_ERROR(need_object());
    if (!surface_ || surface_->points.empty()) {
        return make_error(ErrorCode::InvalidArgument, "This object has no surface for bones");
    }
    if (!bones_.empty()) {
        return make_error(ErrorCode::InvalidArgument,
                          "This object has bones already. Remove them first");
    }
    const Scene& scene = document.scene();
    const auto world = scene::decompose(scene.world_matrix(scene.find(object_)));
    if (!world) {
        return make_error(ErrorCode::InvalidArgument,
                          "An object that is scaled to zero cannot have bones");
    }
    const Scene made = scene::make_skeleton(kind, *surface_, world->scale, links);
    SceneEdit edit;
    made.visit([&](Entity entity, const Mat4&) {
        const Entity parent = made.parent(entity);
        edit.create.push_back({made.id(entity), parent == Entity{} ? object_ : made.id(parent),
                               made.name(entity), made.local(entity), made.components(entity)});
    });
    NF_RETURN_IF_ERROR(document.apply(edit, "Add skeleton"));
    sync(document);
    return {};
}

Status RigEditor::remove_skeleton(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    SceneEdit edit;
    std::vector<Entity> roots;
    for (const EntityId id : bones_) {
        // Everything from right below the object, if that is only there for the skeleton.
        Entity top = scene.find(id);
        for (Entity e = scene.parent(top); e != object && e != Entity{}; e = scene.parent(e)) {
            const scene::Components& c = scene.components(e);
            if (c.shape || c.model || c.light || c.particles) {
                break;
            }
            top = e;
        }
        const bool inside = std::ranges::any_of(
            roots, [&](Entity root) { return root == top || scene.is_ancestor(root, top); });
        if (!inside) {
            roots.push_back(top);
            edit.destroy.push_back(scene.id(top));
        }
    }
    scene::Components components = scene.components(object);
    if (components.skin) {
        components.skin.reset();
        edit.change.push_back({object_, scene.local(object), components});
    }
    document.select(object_);
    NF_RETURN_IF_ERROR(document.apply(edit, "Remove skeleton"));
    document.select(object_);
    sync(document);
    return {};
}

Status RigEditor::add_bone(Document& document, std::optional<Vec3> tip) {
    NF_RETURN_IF_ERROR(need_object());
    if (mode_ != Mode::Build) {
        NF_RETURN_IF_ERROR(set_mode(document, Mode::Build));
    }
    const Scene& scene = document.scene();
    if (bones_.empty()) {
        NF_RETURN_IF_ERROR(add_skeleton(document, scene::Skeleton::Chain, 1));
        document.select(bones_.front());
        sync(document);
        return {};
    }
    if (bones_.size() >= geometry::max_bones) {
        return make_error(ErrorCode::InvalidArgument, "An object can have {} bones at most",
                          geometry::max_bones);
    }
    if (!bone_.valid()) {
        return make_error(ErrorCode::InvalidArgument, "Select the bone that the new one continues");
    }
    const Entity parent = scene.find(bone_);
    const float length_above = scene.components(parent).bone->length;
    SceneEdit::New bone;
    bone.id = EntityId::generate();
    bone.parent = bone_;
    bone.name = free_name(scene, bones_, scene.name(parent));
    bone.local.position = {0.0F, length_above, 0.0F};
    bone.components.bone = scene::BoneComponent{length_above};
    if (tip) {
        const auto inverse = affine_inverse(scene.world_matrix(parent));
        const Vec3 way = inverse ? transform_point(*inverse, *tip) - bone.local.position : Vec3{};
        const float size = length(way);
        if (size > length_above * 0.001F) {
            bone.local.rotation = turn_between({0.0F, 1.0F, 0.0F}, way * (1.0F / size));
            bone.components.bone->length =
                std::clamp(size, scene::min_bone_length, scene::max_bone_length);
        }
    }
    SceneEdit edit;
    edit.create.push_back(bone);
    NF_RETURN_IF_ERROR(document.apply(edit, "Add bone"));
    document.select(bone.id);
    sync(document);
    return {};
}

Status RigEditor::remove_bone(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    if (!bone_.valid()) {
        return make_error(ErrorCode::InvalidArgument, "Select a bone first");
    }
    if (mode_ != Mode::Build) {
        NF_RETURN_IF_ERROR(set_mode(document, Mode::Build));
    }
    const Scene& scene = document.scene();
    const EntityId id = bone_;
    const Entity bone = scene.find(id);
    const Entity parent = scene.parent(bone);
    // Everything below it is made again, one step higher.
    SceneEdit edit;
    edit.destroy.push_back(id);
    std::vector<Entity> pending(scene.children(bone).rbegin(), scene.children(bone).rend());
    while (!pending.empty()) {
        const Entity entity = pending.back();
        pending.pop_back();
        scene::Transform local = scene.local(entity);
        EntityId above = scene.id(scene.parent(entity));
        if (above == id) {
            above = scene.id(parent);
            const auto higher = scene::decompose(scene.local(bone).matrix() * local.matrix());
            local = higher.value_or(local);
        }
        edit.create.push_back(
            {scene.id(entity), above, scene.name(entity), local, scene.components(entity)});
        const auto children = scene.children(entity);
        pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    const bool parent_is_bone = scene.components(parent).bone.has_value();
    NF_RETURN_IF_ERROR(document.apply(edit, "Remove bone"));
    document.select(parent_is_bone ? scene.id(parent) : object_);
    sync(document);
    return {};
}

EntityId RigEditor::counterpart(const Scene& scene, EntityId id) const {
    const std::string wanted = other_side(scene.name(scene.find(id)));
    for (const EntityId other : bones_) {
        if (!wanted.empty() && scene.name(scene.find(other)) == wanted) {
            return other;
        }
    }
    return {};
}

Status RigEditor::mirror_bones(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    if (mode_ != Mode::Build) {
        NF_RETURN_IF_ERROR(set_mode(document, Mode::Build));
    }
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    Mat4 flip;
    flip.at(0, 0) = -1.0F;
    SceneEdit edit;
    // Where each bone is in the space of the object, and which one is the other of a pair.
    std::unordered_map<EntityId, Mat4, scene::EntityIdHash> places;
    std::unordered_map<EntityId, EntityId, scene::EntityIdHash> pairs;
    bool any = false;
    for (const EntityId id : bones_) {
        const Entity bone = scene.find(id);
        const std::string& name = scene.name(bone);
        if (!name.ends_with(".L") || name.size() < 3) {
            continue;
        }
        any = true;
        const Entity parent = scene.parent(bone);
        const auto other_parent = pairs.find(scene.id(parent));
        const EntityId above =
            other_parent != pairs.end() ? other_parent->second : scene.id(parent);
        EntityId other = counterpart(scene, id);
        const bool is_new = !other.valid();
        if (is_new) {
            other = EntityId::generate();
        } else if (scene.id(scene.parent(scene.find(other))) != above) {
            return make_error(
                ErrorCode::InvalidArgument,
                "'{}' hangs below another bone than on the left side. Delete it first",
                other_side(name));
        }
        pairs.emplace(id, other);
        const Mat4 place = flip * scene::matrix_between(scene, bone, object) * flip;
        places.emplace(other, place);
        const auto known = places.find(above);
        const auto inverse = affine_inverse(
            known != places.end() ? known->second
                                  : scene::matrix_between(scene, scene.find(above), object));
        const auto local = inverse ? scene::decompose(*inverse * place) : std::nullopt;
        if (!local) {
            return make_error(ErrorCode::InvalidArgument, "'{}' cannot be mirrored", name);
        }
        if (is_new) {
            edit.create.push_back({other, above, other_side(name), *local, scene.components(bone)});
        } else {
            scene::Components components = scene.components(scene.find(other));
            components.bone = scene.components(bone).bone;
            edit.change.push_back({other, *local, components});
        }
    }
    if (!any) {
        return make_error(ErrorCode::InvalidArgument,
                          "No bone is on the left side. End their names with .L");
    }
    NF_RETURN_IF_ERROR(document.apply(edit, "Mirror bones"));
    sync(document);
    return {};
}

Status RigEditor::refine(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    const auto& shape = document.scene().shape(document.scene().find(object_));
    if (!shape) {
        return make_error(ErrorCode::InvalidArgument,
                          "Only shapes can get more points, and no imported models");
    }
    const scene::MeshRef mesh = scene::modeled(*shape);
    if (mesh->faces.size() > 100'000) {
        return make_error(ErrorCode::InvalidArgument, "This shape is fine enough");
    }
    geometry::FaceSet all;
    for (std::uint32_t f = 0; f < mesh->faces.size(); ++f) {
        all.insert(all.end(), f);
    }
    auto made = geometry::subdivide_faces(*mesh, all);
    if (!made) {
        return made.error();
    }
    scene::ShapeComponent changed = *shape;
    const std::vector<EntityId> selected = document.selected();
    NF_RETURN_IF_ERROR(
        document.set_mesh(object_, scene::MeshRef(std::move(made).value().mesh), "More points"));
    document.select({});
    for (const EntityId id : selected) {
        document.toggle_selected(id);
    }
    sync(document);
    return {};
}

std::vector<geometry::BoneLine> RigEditor::rest_lines(const Scene& scene) const {
    const Entity object = scene.find(object_);
    const auto& skin = scene.components(object).skin;
    std::vector<geometry::BoneLine> lines;
    for (const EntityId id : bones_) {
        const Entity bone = scene.find(id);
        geometry::BoneLine line = scene::bone_line(scene, object, bone);
        if (skin && skin->bend) { // It is posed right now, but the points are at rest.
            const auto known =
                std::ranges::find(skin->bones, id, &scene::SkinComponent::Bone::bone);
            if (known != skin->bones.end()) {
                line = {transform_point(known->rest, {}),
                        transform_point(known->rest,
                                        {0.0F, scene.components(bone).bone->length, 0.0F})};
            }
        }
        lines.push_back(line);
    }
    return lines;
}

Status RigEditor::bind(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    if (bones_.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Add some bones first");
    }
    if (bones_.size() > geometry::max_bones) {
        return make_error(ErrorCode::InvalidArgument, "An object can have {} bones at most",
                          geometry::max_bones);
    }
    if (!surface_ || surface_->points.empty()) {
        return make_error(ErrorCode::InvalidArgument, "This object has no surface for bones");
    }
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    scene::Components components = scene.components(object);
    const auto old = components.skin;
    scene::SkinComponent skin;
    for (const EntityId id : bones_) {
        Mat4 rest = scene::matrix_between(scene, scene.find(id), object);
        if (old && old->bend) {
            const auto known = std::ranges::find(old->bones, id, &scene::SkinComponent::Bone::bone);
            rest = known != old->bones.end() ? known->rest : rest;
        }
        skin.bones.push_back({id, rest});
    }
    // Weights are for bones in the world's proportions, also if the object is stretched.
    geometry::Surface surface = *surface_;
    std::vector<geometry::BoneLine> lines = rest_lines(scene);
    if (const auto world = scene::decompose(scene.world_matrix(object))) {
        const Mat4 stretch = scaling(world->scale);
        for (Vec3& p : surface.points) {
            p = transform_point(stretch, p);
        }
        for (geometry::BoneLine& line : lines) {
            line = {transform_point(stretch, line.from), transform_point(stretch, line.to)};
        }
    }
    skin.weights = scene::WeightsRef(geometry::automatic_weights(surface, lines));
    if (components.shape && components.shape->shape != scene::Shape::Custom) {
        const bool round = components.shape->shape == scene::Shape::Sphere;
        components.shape->mesh = scene::modeled(*components.shape);
        components.shape->shape = scene::Shape::Custom;
        components.shape->smooth = round;
    }
    components.skin = std::move(skin);
    SceneEdit edit;
    edit.change.push_back({object_, scene.local(object), components});
    NF_RETURN_IF_ERROR(document.apply(edit, "Bind bones"));
    sync(document);
    return {};
}

std::vector<RigEditor::Joint> RigEditor::joints(const Scene& scene) const {
    std::vector<Joint> joints;
    const auto add = [&](Vec3 place, float size, EntityId bone, bool begins) {
        auto found = std::ranges::find_if(joints, [&](const Joint& joint) {
            return length(joint.place - place) <= size * 0.01F;
        });
        if (found == joints.end()) {
            found = joints.insert(joints.end(), Joint{place, {}, {}});
        }
        (begins ? found->begin : found->end).push_back(bone);
    };
    for (const EntityId id : bones_) {
        const Entity bone = scene.find(id);
        const Mat4 world = scene.world_matrix(bone);
        const Vec3 from = transform_point(world, {});
        const Vec3 to = transform_point(world, {0.0F, scene.components(bone).bone->length, 0.0F});
        const float size = length(to - from);
        add(from, size, id, true);
        add(to, size, id, false);
    }
    return joints;
}

std::optional<SceneEdit>
RigEditor::place(const Scene& scene, const std::vector<std::pair<EntityId, Ends>>& ends) const {
    std::unordered_map<EntityId, Mat4, scene::EntityIdHash> worlds;
    std::unordered_map<EntityId, float, scene::EntityIdHash> lengths;
    for (const auto& [id, goal] : ends) {
        const Entity bone = scene.find(id);
        const Mat4 before = scene.world_matrix(bone);
        const Vec3 up = transform_direction(before, {0.0F, 1.0F, 0.0F});
        const Vec3 way = goal.to - goal.from;
        const float unit = length(up);
        const float size = length(way);
        if (!(unit > 0.0F) || size < unit * scene::min_bone_length * 10.0F) {
            return std::nullopt;
        }
        const Quat turn = turn_between(up * (1.0F / unit), way * (1.0F / size));
        worlds[id] = translation(goal.from) * rotation(turn) *
                     translation(-transform_point(before, {})) * before;
        lengths[id] = size / unit;
    }
    SceneEdit edit;
    for (const EntityId id : bones_) {
        const Entity bone = scene.find(id);
        const EntityId parent = scene.id(scene.parent(bone));
        const auto own = worlds.find(id);
        const auto above = worlds.find(parent);
        if (own == worlds.end() && above == worlds.end()) {
            continue;
        }
        const auto inverse = affine_inverse(
            above != worlds.end() ? above->second : scene.world_matrix(scene.parent(bone)));
        const auto local =
            inverse ? scene::decompose(
                          *inverse * (own != worlds.end() ? own->second : scene.world_matrix(bone)))
                    : std::nullopt;
        if (!local) {
            return std::nullopt;
        }
        scene::Components components = scene.components(bone);
        if (const auto changed = lengths.find(id); changed != lengths.end()) {
            components.bone->length =
                std::clamp(changed->second, scene::min_bone_length, scene::max_bone_length);
        }
        scene::Transform clean = *local;
        clean.scale = scene.local(bone).scale; // Turning does not change it, rounding would.
        edit.change.push_back({id, clean, components});
    }
    return edit;
}

Status RigEditor::move_joint(Document& document, const Joint& joint, Vec3 place_wanted) {
    NF_RETURN_IF_ERROR(need_object());
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    std::vector<std::pair<EntityId, Ends>> ends;
    const auto set = [&](EntityId id, bool begins, Vec3 to) {
        auto found = std::ranges::find(ends, id, &std::pair<EntityId, Ends>::first);
        if (found == ends.end()) {
            const Entity bone = scene.find(id);
            const Mat4 world = scene.world_matrix(bone);
            const Ends now{
                transform_point(world, {}),
                transform_point(world, {0.0F, scene.components(bone).bone->length, 0.0F})};
            found = ends.insert(ends.end(), {id, now});
        }
        (begins ? found->second.from : found->second.to) = to;
    };
    for (const EntityId id : joint.begin) {
        set(id, true, place_wanted);
    }
    for (const EntityId id : joint.end) {
        set(id, false, place_wanted);
    }
    const Mat4 world = scene.world_matrix(object);
    if (const auto inverse = affine_inverse(world); mirror && inverse) {
        const Vec3 opposite =
            transform_point(world, flipped(transform_point(*inverse, place_wanted)));
        for (const bool begins : {true, false}) {
            for (const EntityId id : begins ? joint.begin : joint.end) {
                if (const EntityId other = counterpart(scene, id); other.valid()) {
                    set(other, begins, opposite);
                }
            }
        }
    }
    const auto edit = place(scene, ends);
    return edit ? document.apply(*edit, "Move joint") : Status(); // Too short for a bone.
}

// --- Posing

Status RigEditor::rest_pose(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    const auto& skin = scene.components(object).skin;
    if (!skin) {
        return make_error(ErrorCode::InvalidArgument, "Connect the bones with the object first");
    }
    std::unordered_map<EntityId, Mat4, scene::EntityIdHash> rest;
    for (const scene::SkinComponent::Bone& bone : skin->bones) {
        rest.emplace(bone.bone, bone.rest);
    }
    std::vector<std::pair<EntityId, scene::Transform>> changes;
    for (const EntityId id : bones_) {
        const Entity bone = scene.find(id);
        const auto own = rest.find(id);
        const Entity parent = scene.parent(bone);
        const auto above = rest.find(scene.id(parent));
        const auto inverse = affine_inverse(
            above != rest.end() ? above->second : scene::matrix_between(scene, parent, object));
        const auto local =
            own != rest.end() && inverse ? scene::decompose(*inverse * own->second) : std::nullopt;
        if (local) {
            changes.emplace_back(id, *local);
        }
    }
    return document.set_transforms(changes, "Rest");
}

// --- Painting

const std::vector<std::uint32_t>& RigEditor::mirrored_points() {
    if (!mirrored_.empty() || !surface_) {
        return mirrored_;
    }
    const std::vector<Vec3>& points = surface_->points;
    float size = 0.0F;
    for (const Vec3 p : points) {
        size = std::max({size, std::abs(p.x), std::abs(p.y), std::abs(p.z)});
    }
    // Points that are nearly mirrored count as well. Cells are larger than what may differ.
    const float cell = std::max(size * 0.002F, 1e-9F);
    using Key = std::tuple<std::int64_t, std::int64_t, std::int64_t>;
    const auto key = [cell](Vec3 p) {
        return Key{std::llround(p.x / cell), std::llround(p.y / cell), std::llround(p.z / cell)};
    };
    std::map<Key, std::vector<std::uint32_t>> cells;
    for (std::uint32_t i = 0; i < points.size(); ++i) {
        cells[key(points[i])].push_back(i);
    }
    mirrored_.resize(points.size());
    for (std::uint32_t i = 0; i < points.size(); ++i) {
        mirrored_[i] = i;
        const Vec3 wanted = flipped(points[i]);
        const auto [x, y, z] = key(wanted);
        float nearest = cell;
        for (std::int64_t dx = -1; dx <= 1; ++dx) {
            for (std::int64_t dy = -1; dy <= 1; ++dy) {
                for (std::int64_t dz = -1; dz <= 1; ++dz) {
                    const auto found = cells.find({x + dx, y + dy, z + dz});
                    if (found == cells.end()) {
                        continue;
                    }
                    for (const std::uint32_t other : found->second) {
                        const float away = length(points[other] - wanted);
                        if (away < nearest) {
                            nearest = away;
                            mirrored_[i] = other;
                        }
                    }
                }
            }
        }
    }
    return mirrored_;
}

Status RigEditor::commit(Document& document, std::vector<geometry::PointWeights> weights,
                         const std::string& label) const {
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    scene::Components components = scene.components(object);
    components.skin->weights = scene::WeightsRef(std::move(weights));
    SceneEdit edit;
    edit.change.push_back({object_, scene.local(object), std::move(components)});
    return document.apply(edit, label);
}

Status RigEditor::begin_stroke(Document& document, const ViewportMapping& mapping, Vec3 centre,
                               geometry::Brush::Mode with) {
    NF_RETURN_IF_ERROR(need_object());
    if (mode_ != Mode::Paint || !weight_number(document.scene())) {
        return make_error(ErrorCode::InvalidArgument, "Choose a bone to paint for");
    }
    if (!surface_ ||
        document.scene().components(document.scene().find(object_)).skin->weights->size() !=
            surface_->points.size()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The shape has changed since its bones were bound. Bind them again");
    }
    if (!neighbours_) {
        neighbours_.emplace(*surface_);
    }
    stroke_ = Stroke{with, centre};
    return dab(document, mapping, centre);
}

Status RigEditor::stroke(Document& document, const ViewportMapping& mapping, Vec3 centre) {
    if (!stroke_) {
        return {};
    }
    const float step = radius * 0.3F * mapping.metres_per_pixel(centre);
    const Vec3 way = centre - stroke_->last;
    const float far = length(way);
    if (!(step > 0.0F) || far < step) {
        return {};
    }
    const int steps = std::min(static_cast<int>(far / step), 50);
    const Vec3 from = stroke_->last;
    for (int i = 1; i <= steps; ++i) {
        stroke_->last = from + way * (static_cast<float>(i) * step / far);
        NF_RETURN_IF_ERROR(dab(document, mapping, stroke_->last));
    }
    return {};
}

Status RigEditor::dab(Document& document, const ViewportMapping& mapping, Vec3 centre) {
    const Scene& scene = document.scene();
    const Entity object = scene.find(object_);
    const auto number = weight_number(scene);
    if (!number || !surface_) {
        return {};
    }
    std::vector<Vec3> places = scene::bent_points(scene, object, *surface_);
    const Mat4 world = scene.world_matrix(object);
    for (Vec3& p : places) {
        p = transform_point(world, p);
    }
    std::vector<bool> reachable;
    if (!through) {
        // Every point of a triangle that one sees from its front.
        reachable.assign(places.size(), false);
        const bool inside_out = determinant3(world) < 0.0F;
        for (const auto& [a, b, c] : surface_->triangles) {
            const float facing =
                dot(cross(places[b] - places[a], places[c] - places[a]), mapping.eye - places[a]);
            if (inside_out ? facing < 0.0F : facing > 0.0F) {
                reachable[a] = reachable[b] = reachable[c] = true;
            }
        }
    }
    const geometry::Brush tool{stroke_->mode, centre, radius * mapping.metres_per_pixel(centre),
                               strength, value};
    const std::vector<geometry::PointWeights>& before = *scene.components(object).skin->weights;
    std::vector<geometry::PointWeights> weights = before;
    if (!geometry::paint(weights, *number, tool, places, *neighbours_, reachable)) {
        return {};
    }
    if (mirror) {
        // The bones of each side change places.
        const auto& bones = scene.components(object).skin->bones;
        std::vector<std::uint16_t> swapped(bones.size());
        for (std::size_t b = 0; b < bones.size(); ++b) {
            const bool exists = scene.find(bones[b].bone) != Entity{};
            const EntityId other = exists ? counterpart(scene, bones[b].bone) : EntityId{};
            const auto found = std::ranges::find(bones, other, &scene::SkinComponent::Bone::bone);
            swapped[b] = static_cast<std::uint16_t>(
                found != bones.end() ? static_cast<std::size_t>(found - bones.begin()) : b);
        }
        const auto flip = [&](geometry::PointWeights point) {
            for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
                point.bones.at(k) =
                    point.weights.at(k) > 0.0F ? swapped[point.bones.at(k)] : std::uint16_t{0};
            }
            return point;
        };
        const std::vector<std::uint32_t>& others = mirrored_points();
        const std::vector<geometry::PointWeights> painted = weights;
        for (std::size_t i = 0; i < weights.size(); ++i) {
            if (painted[i] == before[i]) {
                continue;
            }
            const std::size_t other = others[i];
            if (other != i) {
                // A point that the brush itself has reached on the other side keeps that.
                if (painted[other] == before[other]) {
                    weights[other] = flip(painted[i]);
                }
            } else if (std::abs(surface_->points[i].x) < 1e-4F) {
                // In the middle, both sides have the same share.
                geometry::PointWeights half;
                for (const geometry::PointWeights& side : {painted[i], flip(painted[i])}) {
                    for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
                        half.add(side.bones.at(k), side.weights.at(k) * 0.5F);
                    }
                }
                half.tidy(painted[i].sum() > 0.999F);
                weights[i] = half;
            }
        }
    }
    return commit(document, std::move(weights), "Paint weights");
}

Status RigEditor::smooth_all(Document& document) {
    NF_RETURN_IF_ERROR(need_object());
    const Scene& scene = document.scene();
    const auto& skin = scene.components(scene.find(object_)).skin;
    if (!bound_ || !surface_ || skin->weights->size() != surface_->points.size()) {
        return make_error(ErrorCode::InvalidArgument, "Connect the bones with the object first");
    }
    if (!neighbours_) {
        neighbours_.emplace(*surface_);
    }
    std::vector<geometry::PointWeights> weights = *skin->weights;
    // So large that the brush is equally strong everywhere.
    float size = 1.0F;
    for (const Vec3 p : surface_->points) {
        size = std::max(size, length(p));
    }
    const geometry::Brush all{geometry::Brush::Mode::Smooth, {}, size * 100.0F, 0.5F, 1.0F};
    (void)geometry::paint(weights, 0, all, surface_->points, *neighbours_, {});
    return commit(document, std::move(weights), "Smooth weights");
}

} // namespace nf::editor
