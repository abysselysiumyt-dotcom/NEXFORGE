// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/document.hpp"

#include "commands.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/sky.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;

/// Old steps are forgotten beyond this, so that long sessions do not fill the memory.
constexpr std::size_t max_history = 1000;

/// The state of an entity after it was moved at a time. Animated channels get keys.
EntityState moved(const scene::Scene& scene, Entity entity, const scene::Transform& to,
                  float time) {
    EntityState state{scene.components(entity), to};
    if (auto& animation = state.components.animation) {
        const scene::Transform& from = scene.local(entity);
        const std::array changed{to.position != from.position, to.rotation != from.rotation,
                                 to.scale != from.scale};
        for (const scene::Channel channel : scene::all_channels) {
            if (changed.at(static_cast<std::size_t>(channel)) && animation->animates(channel)) {
                animation->set_key(channel, time, to);
            }
        }
    }
    return state;
}

/// The same movement, seen from another parent. Nothing if that is impossible.
std::optional<scene::AnimationComponent> seen_from(const scene::AnimationComponent& animation,
                                                   const scene::Transform& rest,
                                                   const Mat4& to_new_parent) {
    scene::AnimationComponent result;
    for (const scene::Channel channel : scene::all_channels) {
        for (const float time : animation.times(channel)) {
            const auto inside =
                scene::decompose(to_new_parent * animation.sample(rest, time).matrix());
            if (!inside) {
                return std::nullopt;
            }
            result.set_key(channel, time, *inside, animation.easing(channel, time));
        }
    }
    return result;
}

} // namespace

Document::Document() {
    const Entity ground = scene_.create("Ground");
    const Entity cube = scene_.create("Cube");
    scene::Components floor;
    floor.shape = scene::ShapeComponent{scene::Shape::Plane, {0.22F, 0.23F, 0.25F}, 0.0F, 0.85F};
    floor.body = scene::BodyComponent{scene::BodyComponent::Type::Fixed};
    scene::Components box;
    box.shape = scene::ShapeComponent{scene::Shape::Cube, {0.90F, 0.28F, 0.05F}};
    box.body = scene::BodyComponent{scene::BodyComponent::Type::Moving};
    const Status results[] = {
        scene_.set_local(ground, {{}, {}, {40.0F, 1.0F, 40.0F}}),
        scene_.set_components(ground, floor),
        scene_.set_local(cube, {{0.0F, 0.5F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}),
        scene_.set_components(cube, box),
    };
    for (const Status& result : results) {
        NF_VERIFY(result.ok(), "the default scene is valid");
    }
    scene::add_sky(scene_);
}

Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;
Document::~Document() = default;

Result<Document> Document::open(const std::filesystem::path& path) {
    auto scene = scene::load_scene(path);
    if (!scene) {
        return scene.error();
    }
    Document document;
    document.scene_ = std::move(scene).value();
    document.path_ = path;
    document.pose();
    return document;
}

Result<Document> Document::recover(const std::filesystem::path& copy,
                                   const std::filesystem::path& original) {
    auto document = open(copy);
    if (document) {
        document.value().path_ = original;
        document.value().first_revision_ = document.value().next_revision_++;
    }
    return document;
}

Status Document::save(const std::filesystem::path& path) {
    NF_RETURN_IF_ERROR(scene::save_scene(scene_to_save(), path));
    path_ = path;
    saved_revision_ = revision();
    end_gesture();
    return {};
}

scene::Scene Document::scene_to_save() const {
    scene::Scene copy = scene_;
    copy.animate(0.0F);
    return copy;
}

void Document::set_time(float time) {
    time_ = std::isfinite(time) ? time : 0.0F;
    pose();
}

void Document::pose() {
    time_ = std::clamp(time_, 0.0F, scene_.timeline().length);
    scene_.animate(time_);
}

void Document::select_subjects(const Command& command) {
    if (const auto subjects = command.subjects(); !subjects.empty()) {
        select_all(subjects);
    }
}

bool Document::is_selected(EntityId id) const {
    return std::ranges::find(selected_, id) != selected_.end();
}

void Document::select(EntityId id) { select_all({id}); }

void Document::select_all(const std::vector<EntityId>& ids) {
    selected_.clear();
    for (const EntityId id : ids) {
        if (scene_.find(id) != Entity{}) {
            selected_.push_back(id);
        }
    }
}

void Document::toggle_selected(EntityId id) {
    if (std::erase(selected_, id) == 0 && scene_.find(id) != Entity{}) {
        selected_.push_back(id);
    }
}

std::vector<EntityId> Document::selected_roots() const {
    std::vector<EntityId> roots;
    for (const EntityId id : selected_) {
        const Entity entity = scene_.find(id);
        const bool below_another = std::ranges::any_of(selected_, [&](EntityId other) {
            return scene_.is_ancestor(scene_.find(other), entity);
        });
        if (!below_another) {
            roots.push_back(id);
        }
    }
    return roots;
}

Result<Entity> Document::find(EntityId id) const {
    const Entity entity = scene_.find(id);
    if (entity == Entity{}) {
        return make_error(ErrorCode::NotFound, "The entity {} does not exist", id.to_string());
    }
    return entity;
}

void Document::execute(std::unique_ptr<Command> command) {
    command->apply(scene_);
    pose();
    const std::vector<EntityId> subjects = command->subjects();

    // Whatever was undone cannot be redone after a new change.
    const bool had_redo = can_redo();
    history_.erase(history_.begin() + static_cast<std::ptrdiff_t>(position_), history_.end());
    const std::uint64_t revision = next_revision_++;
    if (!had_redo && !history_.empty() && history_.back().gesture == gesture_ &&
        history_.back().command->absorb(*command)) {
        history_.back().revision = revision;
    } else {
        history_.push_back({std::move(command), revision, gesture_});
        ++position_;
    }
    if (history_.size() > max_history) {
        first_revision_ = history_.front().revision;
        history_.erase(history_.begin());
        --position_;
    }
    if (!subjects.empty()) {
        select_all(subjects);
    }
}

Result<EntityId> Document::create(std::string name, std::optional<scene::ShapeComponent> shape,
                                  EntityId parent, const scene::Transform& local) {
    scene::Components components;
    components.shape = shape;
    return create(std::move(name), components, parent, local);
}

Result<EntityId> Document::create(std::string name, const scene::Components& components,
                                  EntityId parent, const scene::Transform& local) {
    parent = home(parent);
    Entity parent_entity;
    if (parent.valid()) {
        const auto found = find(parent);
        if (!found) {
            return found.error();
        }
        parent_entity = found.value();
    }
    NF_RETURN_IF_ERROR(components.check());
    if (!local.valid()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The position, rotation or scale is not valid");
    }
    std::string label = "Create " + name;
    Subtree subtree = Subtree::single(std::move(name), local, components, parent,
                                      scene_.children(parent_entity).size());
    const EntityId id = subtree.root();
    execute(make_create_command(std::move(label), std::move(subtree)));
    return id;
}

EntityId Document::create_sky() {
    scene::Scene made;
    return add(Subtree::copy_from(made, scene::add_sky(made)), "Sky", {});
}

EntityId Document::create_effect(scene::Effect effect, Vec3 place) {
    scene::Scene made;
    scene::add_effect(made, effect, {});
    return insert(made, place);
}

EntityId Document::create_water(scene::WaterKind kind, Vec3 place) {
    scene::Scene made;
    scene::add_water(made, kind, {});
    return insert(made, place);
}

EntityId Document::insert(const scene::Scene& from, Vec3 place) {
    NF_VERIFY(!from.children({}).empty(), "there is nothing to insert");
    const Entity root = from.children({}).front();
    Subtree subtree = Subtree::copy_from(from, root);
    subtree.renew_ids();
    return add(std::move(subtree), from.name(root), place);
}

EntityId Document::add(Subtree subtree, const std::string& name, Vec3 place) {
    const Entity parent = scene_.find(root_);
    if (parent != Entity{}) {
        if (const auto inside = affine_inverse(scene_.world_matrix(parent))) {
            place = transform_point(*inside, place);
        }
    }
    subtree.place_at(place);
    subtree.set_parent(parent == Entity{} ? EntityId{} : root_);
    subtree.set_index(scene_.children(parent).size());
    const EntityId id = subtree.root();
    execute(make_create_command("Create " + name, std::move(subtree)));
    return id;
}

Status Document::refuse_root(const std::vector<EntityId>& ids) const {
    if (root_.valid() && std::ranges::find(ids, root_) != ids.end()) {
        return make_error(ErrorCode::InvalidArgument,
                          "'{}' is the whole effect. Delete or copy its file instead",
                          scene_.name(scene_.find(root_)));
    }
    return {};
}

Result<scene::Scene> Document::extract(EntityId id) const {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    Subtree subtree = Subtree::copy_from(scene_, entity.value());
    subtree.place_at({});
    subtree.set_index(0);
    scene::Scene alone;
    subtree.add_to(alone);
    return alone;
}

Result<EntityId> Document::duplicate(EntityId id) {
    NF_RETURN_IF_ERROR(refuse_root({id}));
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    Subtree subtree = Subtree::copy_from(scene_, entity.value());
    subtree.renew_ids();
    subtree.set_index(scene_.sibling_index(entity.value()) + 1);
    const EntityId copy = subtree.root();
    execute(make_create_command("Duplicate " + scene_.name(entity.value()), std::move(subtree)));
    return copy;
}

Status Document::destroy(EntityId id) {
    NF_RETURN_IF_ERROR(refuse_root({id}));
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    execute(make_destroy_command("Delete " + scene_.name(entity.value()),
                                 Subtree::copy_from(scene_, entity.value())));
    return {};
}

Status Document::rename(EntityId id, std::string name) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    const std::string before = scene_.name(entity.value());
    if (name == before) {
        return {};
    }
    const std::string label = "Rename " + before;
    std::vector<std::unique_ptr<Command>> commands;
    commands.push_back(make_rename_command(label, id, before, name));
    // Emitters that begin at the particles of this one know it by its name.
    for (const Entity other : scene_.children(scene_.parent(entity.value()))) {
        EntityState state{scene_.components(other), scene_.local(other)};
        if (!state.components.particles || !scene_.components(entity.value()).particles) {
            continue;
        }
        for (scene::ParticleModule& module : state.components.particles->modules) {
            if (module.type == scene::ModuleType::SpawnFromOther && module.source == before) {
                module.source = name;
            }
        }
        EntityState old{scene_.components(other), scene_.local(other)};
        if (state != old) {
            commands.push_back(
                make_state_command("", scene_.id(other), std::move(old), std::move(state)));
        }
    }
    if (commands.size() == 1) {
        execute(std::move(commands.front()));
    } else {
        execute(make_group_command(label, std::move(commands)));
        select(id);
    }
    return {};
}

Status Document::set_transform(EntityId id, const scene::Transform& transform) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    if (!transform.valid()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The position, rotation or scale is not valid");
    }
    const scene::Transform before = scene_.local(entity.value());
    if (transform != before) {
        execute(make_state_command("Move " + scene_.name(entity.value()), id,
                                   {scene_.components(entity.value()), before},
                                   moved(scene_, entity.value(), transform, time_)));
    }
    return {};
}

Status Document::set_transforms(const std::vector<std::pair<EntityId, scene::Transform>>& changes,
                                const std::string& verb) {
    std::vector<std::unique_ptr<Command>> commands;
    bool changed = false;
    std::string name;
    for (const auto& [id, transform] : changes) {
        const auto entity = find(id);
        if (!entity) {
            return entity.error();
        }
        if (!transform.valid()) {
            return make_error(ErrorCode::InvalidArgument,
                              "The position, rotation or scale is not valid");
        }
        const scene::Transform before = scene_.local(entity.value());
        changed |= transform != before;
        name = scene_.name(entity.value());
        commands.push_back(make_state_command("", id, {scene_.components(entity.value()), before},
                                              moved(scene_, entity.value(), transform, time_)));
    }
    if (changed) {
        const std::string label = commands.size() == 1
                                      ? verb + " " + name
                                      : std::format("{} {} objects", verb, commands.size());
        // Moving a selection must not change what is selected, for example when a parent
        // and its child are both selected but only the parent is moved.
        const std::vector<EntityId> selected = selected_;
        execute(make_group_command(label, std::move(commands)));
        select_all(selected);
    }
    return {};
}

Status Document::set_animations(const std::vector<AnimationChange>& changes,
                                const std::string& label) {
    std::vector<std::unique_ptr<Command>> commands;
    bool changed = false;
    for (const AnimationChange& change : changes) {
        const auto entity = find(change.entity);
        if (!entity) {
            return entity.error();
        }
        const EntityState before{scene_.components(entity.value()), scene_.local(entity.value())};
        EntityState after = before;
        after.components.animation = change.animation;
        if (change.animation && change.animation->empty()) {
            after.components.animation.reset();
        }
        NF_RETURN_IF_ERROR(after.components.check());
        changed |= before != after;
        commands.push_back(make_state_command("", change.entity, before, after));
    }
    if (changed) {
        const std::vector<EntityId> selected = selected_;
        execute(make_group_command(label, std::move(commands)));
        select_all(selected);
    }
    return {};
}

Status Document::apply(const SceneEdit& edit, const std::string& label) {
    std::vector<std::unique_ptr<Command>> commands;
    // Each command needs the scene as the ones before left it. So they are applied while they are
    // made, and taken back at the end.
    const auto add = [&](std::unique_ptr<Command> command) {
        command->apply(scene_);
        commands.push_back(std::move(command));
    };
    const auto take_back = [&] {
        for (auto command = commands.rbegin(); command != commands.rend(); ++command) {
            (*command)->revert(scene_);
        }
    };
    const auto make = [&]() -> Status {
        NF_RETURN_IF_ERROR(refuse_root(edit.destroy));
        for (const EntityId id : edit.destroy) {
            const auto entity = find(id);
            if (!entity) {
                return entity.error();
            }
            add(make_destroy_command("", Subtree::copy_from(scene_, entity.value())));
        }
        for (const SceneEdit::New& item : edit.create) {
            if (item.parent.valid()) {
                if (const auto parent = find(item.parent); !parent) {
                    return parent.error();
                }
            }
            NF_RETURN_IF_ERROR(item.components.check());
            if (!item.id.valid() || scene_.find(item.id) != Entity{} || !item.local.valid()) {
                return make_error(ErrorCode::InvalidArgument, "'{}' cannot be created", item.name);
            }
            Subtree subtree =
                Subtree::single(item.name, item.local, item.components, home(item.parent),
                                std::numeric_limits<std::size_t>::max());
            subtree.set_root(item.id);
            add(make_create_command("", std::move(subtree)));
        }
        for (const SceneEdit::Change& item : edit.change) {
            const auto entity = find(item.id);
            if (!entity) {
                return entity.error();
            }
            NF_RETURN_IF_ERROR(item.components.check());
            if (!item.local.valid()) {
                return make_error(ErrorCode::InvalidArgument,
                                  "The position, rotation or scale is not valid");
            }
            EntityState before{scene_.components(entity.value()), scene_.local(entity.value())};
            add(make_state_command("", item.id, std::move(before), {item.components, item.local}));
        }
        return {};
    };
    const Status made = make();
    take_back();
    if (made && !commands.empty()) {
        const std::vector<EntityId> selected = selected_;
        execute(make_group_command(label, std::move(commands)));
        select_all(selected);
    }
    return made;
}

Status Document::add_keys(const std::vector<EntityId>& ids,
                          const std::vector<scene::Channel>& channels) {
    std::vector<AnimationChange> changes;
    for (const EntityId id : ids) {
        const auto entity = find(id);
        if (!entity) {
            return entity.error();
        }
        auto animation =
            scene_.components(entity.value()).animation.value_or(scene::AnimationComponent{});
        for (const scene::Channel channel : channels) {
            animation.set_key(channel, time_, scene_.local(entity.value()));
        }
        changes.push_back({id, std::move(animation)});
    }
    return changes.empty() ? Status() : set_animations(changes, "Add keys");
}

Status Document::set_timeline(const scene::Timeline& timeline) {
    const scene::Timeline before = scene_.timeline();
    NF_RETURN_IF_ERROR(scene::Scene().set_timeline(timeline)); // Only checks it.
    if (timeline != before) {
        execute(make_timeline_command("Change timeline", before, timeline));
    }
    return {};
}

Status Document::destroy_selected() {
    NF_RETURN_IF_ERROR(refuse_root(selected_));
    std::vector<std::unique_ptr<Command>> commands;
    std::string name;
    // Each subtree remembers its place among its siblings. So they have to be copied one
    // after the other, each from the scene without the ones before.
    for (const EntityId id : selected_roots()) {
        const Entity entity = scene_.find(id);
        name = scene_.name(entity);
        commands.push_back(make_destroy_command("", Subtree::copy_from(scene_, entity)));
        commands.back()->apply(scene_);
    }
    if (commands.empty()) {
        return {};
    }
    for (auto command = commands.rbegin(); command != commands.rend(); ++command) {
        (*command)->revert(scene_);
    }
    const std::string label =
        commands.size() == 1 ? "Delete " + name : std::format("Delete {} objects", commands.size());
    execute(make_group_command(label, std::move(commands)));
    return {};
}

Status Document::duplicate_selected() {
    NF_RETURN_IF_ERROR(refuse_root(selected_));
    if (const auto roots = selected_roots(); roots.size() == 1) {
        const auto copy = duplicate(roots.front()); // This puts it next to the original.
        return copy ? Status() : copy.error();
    }
    std::vector<std::unique_ptr<Command>> commands;
    for (const EntityId id : selected_roots()) {
        const Entity entity = scene_.find(id);
        Subtree subtree = Subtree::copy_from(scene_, entity);
        subtree.renew_ids();
        // At the end, so that it does not matter in which order the copies are added.
        subtree.set_index(std::numeric_limits<std::size_t>::max());
        commands.push_back(make_create_command("", std::move(subtree)));
    }
    if (commands.empty()) {
        return {};
    }
    const std::string label = std::format("Duplicate {} objects", commands.size());
    execute(make_group_command(label, std::move(commands)));
    return {};
}

void Document::cancel_gesture() {
    if (!can_redo() && can_undo() && history_.back().gesture == gesture_) {
        const std::vector<EntityId> selected = selected_;
        undo();
        history_.pop_back();
        select_all(selected);
    }
}

Status Document::set_shape(EntityId id, const std::optional<scene::ShapeComponent>& shape) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    scene::Components changed = scene_.components(entity.value());
    changed.shape = shape;
    return set_components(id, changed);
}

Status Document::set_components(EntityId id, const scene::Components& components) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    NF_RETURN_IF_ERROR(components.check());
    const scene::Components before = scene_.components(entity.value());
    if (components != before) {
        const char* what = components.shape != before.shape           ? "shape"
                           : components.light != before.light         ? "light"
                           : components.body != before.body           ? "physics"
                           : components.sky != before.sky             ? "sky"
                           : components.clouds != before.clouds       ? "clouds"
                           : components.fog != before.fog             ? "fog"
                           : components.particles != before.particles ? "particles"
                           : components.effect != before.effect       ? "effect"
                           : components.water != before.water         ? "water"
                           : components.bone != before.bone           ? "bone"
                           : components.skin != before.skin           ? "weights"
                                                                      : "model";
        const scene::Transform& local = scene_.local(entity.value());
        execute(
            make_state_command(std::format("Change {} of {}", what, scene_.name(entity.value())),
                               id, {before, local}, {components, local}));
    }
    return {};
}

Status Document::set_mesh(EntityId id, scene::MeshRef mesh, const std::string& label) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    const scene::Components before = scene_.components(entity.value());
    if (!before.shape) {
        return make_error(ErrorCode::InvalidArgument, "'{}' has no shape to model",
                          scene_.name(entity.value()));
    }
    scene::Components after = before;
    after.shape->shape = scene::Shape::Custom;
    after.shape->mesh = std::move(mesh);
    if (after.skin && after.skin->weights && after.shape->mesh) {
        NF_RETURN_IF_ERROR(geometry::validate(*after.shape->mesh));
        after.skin->weights = scene::WeightsRef(geometry::transfer_weights(
            geometry::surface_of(*scene::modeled(*before.shape)), *before.skin->weights,
            geometry::surface_of(*after.shape->mesh)));
    }
    NF_RETURN_IF_ERROR(after.check());
    const scene::Transform& local = scene_.local(entity.value());
    execute(make_state_command(label, id, {before, local}, {after, local}));
    return {};
}

Status Document::reparent(EntityId id, EntityId parent) {
    parent = id == root_ ? parent : home(parent);
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    Entity new_parent;
    if (parent.valid()) {
        const auto found = find(parent);
        if (!found) {
            return found.error();
        }
        new_parent = found.value();
    }
    const Entity old_parent = scene_.parent(entity.value());
    if (new_parent == old_parent) {
        return {};
    }
    const Placement before{old_parent == Entity{} ? EntityId{} : scene_.id(old_parent),
                           scene_.sibling_index(entity.value()), scene_.local(entity.value()),
                           scene_.components(entity.value()).animation};
    auto animation = before.animation;
    if (animation) {
        const auto world = [this](Entity e) {
            return e == Entity{} ? Mat4{} : scene_.world_matrix(e);
        };
        const auto to_new = affine_inverse(world(new_parent));
        animation = to_new ? seen_from(*animation, before.local, *to_new * world(old_parent))
                           : std::nullopt;
        if (!animation) {
            return make_error(ErrorCode::InvalidArgument,
                              "'{}' cannot keep its animation below something scaled to zero",
                              scene_.name(entity.value()));
        }
    }
    // Scene knows how to keep the place in the world. Let it do the work once, note the
    // result, and put everything back for the command.
    NF_RETURN_IF_ERROR(
        scene_.set_parent(entity.value(), new_parent, scene::ReparentMode::KeepWorld));
    const Placement after{parent, scene_.sibling_index(entity.value()),
                          scene_.local(entity.value()), std::move(animation)};
    auto command = make_reparent_command("Move " + scene_.name(entity.value()) + " in hierarchy",
                                         id, before, after);
    command->revert(scene_);
    execute(std::move(command));
    return {};
}

std::string Document::undo_label() const {
    return can_undo() ? history_[position_ - 1].command->label() : "";
}

std::string Document::redo_label() const {
    return can_redo() ? history_[position_].command->label() : "";
}

void Document::undo() {
    if (can_undo()) {
        Command& command = *history_[--position_].command;
        command.revert(scene_);
        pose();
        select_subjects(command);
        end_gesture();
    }
}

void Document::redo() {
    if (can_redo()) {
        Command& command = *history_[position_++].command;
        command.apply(scene_);
        pose();
        select_subjects(command);
        end_gesture();
    }
}

} // namespace nf::editor
