// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/mesh_editor.hpp"

#include "nexforge/core/log.hpp"
#include "nexforge/scene/shape_mesh.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>

namespace nf::editor {
namespace {

using geometry::Edge;
using geometry::EdgeSet;
using geometry::FaceSet;
using geometry::Modeled;
using geometry::PointSet;
using geometry::PolyMesh;
using Index = std::uint32_t;

constexpr std::size_t most_remembered = 100;
/// Checking what hides what takes points times triangles. Beyond this, only the direction in
/// which faces look counts.
constexpr std::size_t most_checks = 4'000'000;

float distance_to_line(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab{b.x - a.x, b.y - a.y};
    const Vec2 ap{p.x - a.x, p.y - a.y};
    const float size = ab.x * ab.x + ab.y * ab.y;
    const float t = size > 0.0F ? std::clamp((ap.x * ab.x + ap.y * ab.y) / size, 0.0F, 1.0F) : 0.0F;
    return std::hypot(ap.x - ab.x * t, ap.y - ab.y * t);
}

float distance(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

/// Where along the way from `from` to `to` a triangle is hit, from either side.
std::optional<float> crossing(Vec3 from, Vec3 way, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 p = cross(way, ac);
    const float determinant = dot(ab, p);
    if (determinant == 0.0F) {
        return std::nullopt;
    }
    const Vec3 s = from - a;
    const float u = dot(s, p) / determinant;
    const Vec3 q = cross(s, ab);
    const float v = dot(way, q) / determinant;
    if (u < 0.0F || v < 0.0F || u + v > 1.0F) {
        return std::nullopt;
    }
    return dot(ac, q) / determinant;
}

float snapped(float value, float step) { return std::round(value / step) * step; }

const char* name_of(MeshEditor::Tool tool) {
    using Tool = MeshEditor::Tool;
    switch (tool) {
    case Tool::Move:
        return "Move";
    case Tool::Turn:
        return "Rotate";
    case Tool::Resize:
        return "Scale";
    case Tool::Extrude:
        return "Extrude";
    case Tool::Inset:
        return "Inset";
    case Tool::Bevel:
        return "Bevel";
    case Tool::LoopCut:
        return "Loop cut";
    case Tool::Handles:
        return "Change points";
    case Tool::None:
        break;
    }
    return "";
}

} // namespace

Status MeshEditor::enter(const Document& document, scene::EntityId id) {
    const scene::Scene& scene = document.scene();
    const scene::Entity entity = scene.find(id);
    if (entity == scene::Entity{}) {
        return make_error(ErrorCode::InvalidArgument, "Select an object to model first");
    }
    if (!scene.shape(entity)) {
        return make_error(ErrorCode::Unsupported, "{}",
                          scene.components(entity).model
                              ? "Imported models cannot be modeled yet. Only shapes can"
                              : "This object has no shape to model");
    }
    if (!affine_inverse(scene.world_matrix(entity))) {
        return make_error(ErrorCode::InvalidArgument,
                          "This object is scaled to zero, so it cannot be modeled");
    }
    id_ = id;
    mesh_ = {};
    remembered_.clear();
    sync(document);
    return {};
}

void MeshEditor::leave(Document& document) {
    cancel(document);
    id_ = {};
    mesh_ = {};
    edge_map_.reset();
    select({}, {}, {});
    remembered_.clear();
}

void MeshEditor::sync(const Document& document) {
    if (!active()) {
        return;
    }
    const scene::Scene& scene = document.scene();
    const scene::Entity entity = scene.find(id_);
    const auto inverse = entity == scene::Entity{} || !scene.shape(entity)
                             ? std::nullopt
                             : affine_inverse(scene.world_matrix(entity));
    if (!inverse) {
        id_ = {};
        tool_ = Tool::None;
        preview_.clear();
        return;
    }
    if (scene.world_matrix(entity) != world_) {
        world_ = scene.world_matrix(entity);
        seen_from_.reset();
    }
    to_local_ = *inverse;
    const scene::MeshRef now = scene::modeled(*scene.shape(entity));
    if (now.get() != mesh_.get()) {
        if (tool_ != Tool::None) { // Undone or replaced while a tool was running.
            tool_ = Tool::None;
            preview_.clear();
        }
        use(now);
        const auto known = std::ranges::find_if(
            remembered_, [&](const auto& entry) { return entry.first.get() == now.get(); });
        if (known != remembered_.end()) {
            points_ = known->second.points;
            edges_ = known->second.edges;
            faces_ = known->second.faces;
        } else {
            select({}, {}, {});
        }
    }
}

void MeshEditor::use(scene::MeshRef mesh) {
    mesh_ = std::move(mesh);
    edge_map_.emplace(*mesh_);
    seen_from_.reset();
}

// --- Selecting

void MeshEditor::select(PointSet points, EdgeSet edges, FaceSet faces) {
    points_ = std::move(points);
    edges_ = std::move(edges);
    faces_ = std::move(faces);
}

void MeshEditor::complete_selection() {
    switch (element_) {
    case Element::Point:
        edges_ = geometry::edges_between(*mesh_, points_);
        faces_ = geometry::faces_between(*mesh_, points_);
        break;
    case Element::Edge:
        points_ = geometry::points_of(edges_);
        faces_.clear();
        for (Index f = 0; f < mesh_->faces.size(); ++f) {
            const auto& face = mesh_->faces[f];
            bool all = true;
            for (std::size_t i = 0; i < face.size() && all; ++i) {
                all = edges_.contains(Edge(face[i], face[(i + 1) % face.size()]));
            }
            if (all) {
                faces_.insert(f);
            }
        }
        break;
    case Element::Face:
        points_ = geometry::points_of(*mesh_, faces_);
        edges_.clear();
        for (const Index f : faces_) {
            const auto& face = mesh_->faces[f];
            for (std::size_t i = 0; i < face.size(); ++i) {
                edges_.insert(Edge(face[i], face[(i + 1) % face.size()]));
            }
        }
        break;
    }
    remember();
}

void MeshEditor::remember() {
    std::erase_if(remembered_,
                  [this](const auto& entry) { return entry.first.get() == mesh_.get(); });
    remembered_.push_back({mesh_, {points_, edges_, faces_}});
    if (remembered_.size() > most_remembered) {
        remembered_.pop_front();
    }
}

void MeshEditor::set_element(Element element) {
    element_ = element;
    if (active()) {
        complete_selection();
    }
}

void MeshEditor::select_all() {
    points_.clear();
    edges_.clear();
    faces_.clear();
    for (Index p = 0; p < mesh_->points.size(); ++p) {
        points_.insert(p);
    }
    for (const auto& entry : edge_map_->all()) {
        edges_.insert(entry.edge);
    }
    for (Index f = 0; f < mesh_->faces.size(); ++f) {
        faces_.insert(f);
    }
    remember();
}

void MeshEditor::select_nothing() {
    select({}, {}, {});
    remember();
}

void MeshEditor::invert_selection() {
    Selection before{points_, edges_, faces_};
    select_all();
    std::erase_if(points_, [&](Index p) { return before.points.contains(p); });
    std::erase_if(edges_, [&](const Edge& e) { return before.edges.contains(e); });
    std::erase_if(faces_, [&](Index f) { return before.faces.contains(f); });
    complete_selection();
}

void MeshEditor::select_connected() {
    points_ = geometry::connected(*mesh_, points_);
    edges_ = geometry::edges_between(*mesh_, points_);
    faces_ = geometry::faces_between(*mesh_, points_);
    remember();
}

const MeshEditor::Visible& MeshEditor::visible(const ViewportMapping& mapping) {
    const Vec3 eye = transform_point(to_local_, mapping.eye);
    if (seen_from_ && *seen_from_ == std::pair{eye, see_through}) {
        return visible_;
    }
    seen_from_ = {eye, see_through};
    const PolyMesh& mesh = *mesh_;
    const auto edges = edge_map_->all();
    visible_.points.assign(mesh.points.size(), see_through);
    visible_.edges.assign(edges.size(), see_through);
    visible_.faces.assign(mesh.faces.size(), see_through);
    if (see_through) {
        return visible_;
    }
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        if (dot(geometry::face_area_normal(mesh, f), eye - geometry::face_centre(mesh, f)) > 0.0F) {
            visible_.faces[f] = true;
            for (const Index p : mesh.faces[f]) {
                visible_.points[p] = true;
            }
        }
    }
    for (std::size_t e = 0; e < edges.size(); ++e) {
        visible_.edges[e] = std::ranges::any_of(
            edges[e].faces, [this](Index f) { return static_cast<bool>(visible_.faces[f]); });
    }
    // What looks this way can still be behind something else.
    std::vector<Index> triangles;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        const auto cut = geometry::triangulate(mesh, f);
        triangles.insert(triangles.end(), cut.begin(), cut.end());
    }
    if ((mesh.points.size() + edges.size() + mesh.faces.size()) * triangles.size() / 3 >
        most_checks) {
        return visible_;
    }
    const auto hidden = [&](Vec3 p) {
        const Vec3 way = p - eye;
        for (std::size_t i = 0; i < triangles.size(); i += 3) {
            const auto t = crossing(eye, way, mesh.points[triangles[i]],
                                    mesh.points[triangles[i + 1]], mesh.points[triangles[i + 2]]);
            if (t && *t > 0.0F && *t < 0.998F) {
                return true;
            }
        }
        return false;
    };
    for (Index p = 0; p < mesh.points.size(); ++p) {
        visible_.points[p] = visible_.points[p] && !hidden(mesh.points[p]);
    }
    for (std::size_t e = 0; e < edges.size(); ++e) {
        const auto [a, b] = edges[e].edge;
        visible_.edges[e] =
            visible_.edges[e] && (visible_.points[a] || visible_.points[b] ||
                                  !hidden((mesh.points[a] + mesh.points[b]) * 0.5F));
    }
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        visible_.faces[f] = visible_.faces[f] && !hidden(geometry::face_centre(mesh, f));
    }
    return visible_;
}

std::optional<Edge> MeshEditor::edge_at(const ViewportMapping& mapping, Vec2 position,
                                        float within) {
    const Visible& seen = visible(mapping);
    const auto edges = edge_map_->all();
    std::optional<Edge> best;
    for (std::size_t e = 0; e < edges.size(); ++e) {
        const auto a = mapping.to_screen(place(edges[e].edge.a));
        const auto b = mapping.to_screen(place(edges[e].edge.b));
        if (!seen.edges[e] || !a || !b) {
            continue;
        }
        const float away = distance_to_line(position, *a, *b);
        if (away <= within) {
            within = away;
            best = edges[e].edge;
        }
    }
    return best;
}

std::optional<Index> MeshEditor::face_at(const geometry::Ray& ray) const {
    const Vec3 from = transform_point(to_local_, ray.origin);
    const Vec3 way = transform_direction(to_local_, ray.direction);
    std::optional<Index> best;
    float nearest = std::numeric_limits<float>::max();
    for (Index f = 0; f < mesh_->faces.size(); ++f) {
        const auto cut = geometry::triangulate(*mesh_, f);
        for (std::size_t i = 0; i < cut.size(); i += 3) {
            const auto t = crossing(from, way, mesh_->points[cut[i]], mesh_->points[cut[i + 1]],
                                    mesh_->points[cut[i + 2]]);
            if (t && *t > 0.0F && *t < nearest) {
                nearest = *t;
                best = f;
            }
        }
    }
    return best;
}

void MeshEditor::click(const ViewportMapping& mapping, const Pointer& pointer, bool add,
                       bool loop) {
    const Selection before{points_, edges_, faces_};
    if (!add) {
        select({}, {}, {});
    }
    // Takes everything away if all of it was selected already.
    const auto toggle = [](auto& set, const auto& items, const auto& old) {
        const bool all = std::ranges::all_of(items, [&](const auto& i) { return old.contains(i); });
        for (const auto& item : items) {
            if (all) {
                set.erase(item);
            } else {
                set.insert(item);
            }
        }
    };
    const auto no_edges = EdgeSet{};
    const auto edge = loop || element_ == Element::Edge ? edge_at(mapping, pointer.position, 14.0F)
                                                        : std::nullopt;
    const EdgeSet hit_edges = !edge  ? no_edges
                              : loop ? geometry::edge_loop(*mesh_, *edge)
                                     : EdgeSet{*edge};
    if (loop && element_ == Element::Point && edge) {
        toggle(points_, geometry::points_of(hit_edges), add ? before.points : PointSet{});
    } else if (loop && element_ == Element::Face && edge) {
        // The faces that a loop cut through this edge would cross.
        FaceSet faces;
        const auto ring = geometry::edge_ring(*mesh_, *edge);
        for (std::size_t i = 0; i + 1 < ring.edges.size() + (ring.closed ? 1U : 0U); ++i) {
            const auto& p = ring.edges[i];
            const auto& q = ring.edges[(i + 1) % ring.edges.size()];
            const auto between =
                geometry::faces_between(*mesh_, PointSet{p.first, p.second, q.first, q.second});
            faces.insert(between.begin(), between.end());
        }
        toggle(faces_, faces, add ? before.faces : FaceSet{});
    } else if (element_ == Element::Edge) {
        toggle(edges_, hit_edges, add ? before.edges : EdgeSet{});
    } else if (element_ == Element::Point) {
        const Visible& seen = visible(mapping);
        std::optional<Index> best;
        float nearest = 16.0F;
        for (Index p = 0; p < mesh_->points.size(); ++p) {
            const auto at = seen.points[p] ? mapping.to_screen(place(p)) : std::nullopt;
            if (at && distance(*at, pointer.position) < nearest) {
                nearest = distance(*at, pointer.position);
                best = p;
            }
        }
        if (best) {
            toggle(points_, PointSet{*best}, add ? before.points : PointSet{});
        }
    } else if (const auto face = face_at(pointer.ray)) {
        toggle(faces_, FaceSet{*face}, add ? before.faces : FaceSet{});
    }
    complete_selection();
}

void MeshEditor::select_box(const ViewportMapping& mapping, Vec2 from, Vec2 to, bool add) {
    if (!add) {
        select({}, {}, {});
    }
    const Visible& seen = visible(mapping);
    const auto inside = [&](Vec3 world) {
        const auto p = mapping.to_screen(world);
        return p && p->x >= std::min(from.x, to.x) && p->x <= std::max(from.x, to.x) &&
               p->y >= std::min(from.y, to.y) && p->y <= std::max(from.y, to.y);
    };
    if (element_ == Element::Point) {
        for (Index p = 0; p < mesh_->points.size(); ++p) {
            if (seen.points[p] && inside(place(p))) {
                points_.insert(p);
            }
        }
    } else if (element_ == Element::Edge) {
        const auto edges = edge_map_->all();
        for (std::size_t e = 0; e < edges.size(); ++e) {
            if (seen.edges[e] && inside(place(edges[e].edge.a)) && inside(place(edges[e].edge.b))) {
                edges_.insert(edges[e].edge);
            }
        }
    } else {
        for (Index f = 0; f < mesh_->faces.size(); ++f) {
            if (seen.faces[f] &&
                inside(transform_point(world_, geometry::face_centre(*mesh_, f)))) {
                faces_.insert(f);
            }
        }
    }
    complete_selection();
}

Vec3 MeshEditor::centre() const {
    Vec3 sum;
    for (const Index p : points_) {
        sum = sum + place(p);
    }
    return points_.empty() ? transform_point(world_, {})
                           : sum * (1.0F / static_cast<float>(points_.size()));
}

// --- Changing

Status MeshEditor::commit(Document& document, Modeled made, const std::string& label) {
    scene::MeshRef mesh(std::move(made.mesh));
    NF_RETURN_IF_ERROR(document.set_mesh(id_, mesh, label));
    use(mesh);
    points_ = std::move(made.points);
    edges_ = std::move(made.edges);
    faces_ = std::move(made.faces);
    remember();
    return {};
}

Status MeshEditor::apply(Document& document, Action action) {
    if (!active() || tool_ != Tool::None) {
        return {};
    }
    const PolyMesh& mesh = *mesh_;
    Result<Modeled> made = make_error(ErrorCode::InvalidArgument, "Unknown");
    const char* label = "";
    switch (action) {
    case Action::Subdivide:
        label = "Subdivide";
        made = geometry::subdivide_faces(mesh, faces_);
        break;
    case Action::Fill:
        label = "Fill";
        made = geometry::fill(mesh, points_);
        break;
    case Action::Merge:
        label = "Merge";
        made = geometry::merge_points(mesh, points_);
        break;
    case Action::MergeClose:
        label = "Merge close points";
        made = geometry::merge_close(mesh, 0.001F);
        break;
    case Action::Dissolve:
        label = "Dissolve edges";
        made = geometry::dissolve_edges(mesh, edges_);
        break;
    case Action::Flip:
        label = "Flip faces";
        made = faces_.empty() ? Result<Modeled>(make_error(ErrorCode::InvalidArgument,
                                                           "Select one or more faces to flip"))
                              : Result<Modeled>(geometry::flip_faces(mesh, faces_));
        if (made) {
            made.value().points = points_;
            made.value().edges = edges_;
        }
        break;
    case Action::Delete:
        label = "Delete part";
        made = element_ == Element::Point  ? geometry::delete_points(mesh, points_)
               : element_ == Element::Edge ? geometry::delete_edges(mesh, edges_)
                                           : geometry::delete_faces(mesh, faces_);
        break;
    }
    if (!made) {
        return made.error();
    }
    document.end_gesture();
    NF_RETURN_IF_ERROR(commit(document, std::move(made).value(), label));
    document.end_gesture();
    return {};
}

Status MeshEditor::begin(Document& document, Tool tool, const ViewportMapping& mapping,
                         const Pointer& pointer) {
    if (!active() || tool_ != Tool::None) {
        return {};
    }
    // Finds out now whether it is possible, and in which direction.
    direction_ = {};
    if (tool == Tool::Extrude) {
        // Faces if there are any, or else the rim of something open.
        const auto made = faces_.empty() ? geometry::extrude_edges(*mesh_, edges_)
                                         : geometry::extrude_faces(*mesh_, faces_);
        if (!made) {
            return made.error();
        }
        // Directions of surfaces turn like normals, others like distances.
        Vec3 way = transform_direction(world_, made.value().direction);
        if (!faces_.empty()) {
            const auto n = normal_matrix(world_);
            const Vec3 d = made.value().direction;
            way = n[0] * d.x + n[1] * d.y + n[2] * d.z;
        }
        direction_ = length(way) > 1e-9F ? normalise(way) : Vec3{0.0F, 1.0F, 0.0F};
    } else if (tool == Tool::Inset || tool == Tool::Bevel) {
        const auto made = tool == Tool::Inset ? geometry::inset_faces(*mesh_, faces_, 0.0F)
                                              : geometry::bevel_edges(*mesh_, edges_, 0.001F);
        if (!made) {
            return made.error();
        }
    } else if (tool != Tool::LoopCut && points_.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Select something of the shape first");
    }
    document.end_gesture();
    tool_ = tool;
    start_mesh_ = mesh_;
    start_selection_ = {points_, edges_, faces_};
    start_pointer_ = pointer;
    start_centre_ = centre();
    axis_.reset();
    typed_.clear();
    amount_ = 0.0F;
    turned_ = 0.0F;
    cuts_ = 1;
    cut_place_ = 0.5F;
    cut_edge_.reset();
    preview_.clear();
    const auto at = mapping.to_screen(start_centre_).value_or(pointer.position);
    last_angle_ = std::atan2(pointer.position.y - at.y, pointer.position.x - at.x);
    return {};
}

std::optional<float> MeshEditor::typed() const {
    float number = 0.0F;
    const char* end = typed_.data() + typed_.size();
    const auto result = std::from_chars(typed_.data(), end, number);
    return result.ec == std::errc() && result.ptr == end && std::isfinite(number)
               ? std::optional(number)
               : std::nullopt;
}

void MeshEditor::type(char character) {
    if (tool_ == Tool::None || tool_ == Tool::Handles) {
        return;
    }
    if (character == '-') { // At any time, as in Blender.
        typed_ = typed_.starts_with('-') ? typed_.substr(1) : "-" + typed_;
    } else if (((character >= '0' && character <= '9') ||
                (character == '.' && typed_.find('.') == std::string::npos)) &&
               typed_.size() < 12) {
        typed_ += character;
    }
    if (tool_ == Tool::LoopCut && typed()) {
        cuts_ = std::clamp(static_cast<int>(*typed()), 1, 50);
    }
}

void MeshEditor::erase_typed() {
    if (!typed_.empty()) {
        typed_.pop_back();
    }
}

void MeshEditor::lock_axis(int axis) { axis_ = axis_ == axis ? std::nullopt : std::optional(axis); }

void MeshEditor::change_cuts(int by) {
    typed_.clear();
    cuts_ = std::clamp(cuts_ + by, 1, 50);
}

Modeled MeshEditor::changed(const Mat4& change) const {
    Modeled made{
        *start_mesh_, start_selection_.points, start_selection_.edges, start_selection_.faces, {}};
    const Mat4 local = to_local_ * change * world_;
    for (const Index p : made.points) {
        made.mesh.points[p] = transform_point(local, made.mesh.points[p]);
    }
    return made;
}

void MeshEditor::show(Document& document, Result<Modeled> made) {
    if (!made) {
        return; // Keeps what was possible last.
    }
    if (const Status status = commit(document, std::move(made).value(), name_of(tool_)); !status) {
        log::warning("modeling", "{}", status.error().message);
    }
}

void MeshEditor::transform(Document& document, const Mat4& change) {
    if (tool_ == Tool::Handles) {
        show(document, changed(change));
    }
}

void MeshEditor::update(Document& document, const ViewportMapping& mapping, const Pointer& pointer,
                        bool snap) {
    if (tool_ == Tool::None || tool_ == Tool::Handles) {
        return;
    }
    if (tool_ == Tool::LoopCut) {
        follow_loop_cut(mapping, pointer);
        return;
    }
    const auto number = typed();
    const Vec3 centre = start_centre_;
    const float pixel = mapping.metres_per_pixel(centre);
    const auto axis_direction = [](int axis) {
        return Vec3{axis == 0 ? 1.0F : 0.0F, axis == 1 ? 1.0F : 0.0F, axis == 2 ? 1.0F : 0.0F};
    };
    // How far the pointer went along a line in the world.
    const auto along = [&](Vec3 direction) {
        const auto from = geometry::closest_on_line(start_pointer_.ray, centre, direction);
        const auto to = geometry::closest_on_line(pointer.ray, centre, direction);
        const float way = from && to ? *to - *from // Or up, if the line points at the viewer.
                                     : (start_pointer_.position.y - pointer.position.y) * pixel;
        return number.value_or(snap ? snapped(way, 0.1F) : way);
    };
    // Lengths in the space of the mesh, if it is scaled.
    const float stretch = std::cbrt(std::abs(determinant3(world_)));
    const auto spread = [&] {
        const float way = distance(pointer.position, start_pointer_.position) * pixel;
        return std::max(number.value_or(snap ? snapped(way, 0.05F) : way), 0.0F);
    };

    switch (tool_) {
    case Tool::Move:
        if (axis_ || number) {
            const Vec3 direction = axis_direction(axis_.value_or(0));
            amount_ = along(direction);
            show(document, changed(translation(direction * amount_)));
        } else {
            const auto from =
                geometry::intersect_plane(start_pointer_.ray, centre, mapping.view_direction);
            const auto to = geometry::intersect_plane(pointer.ray, centre, mapping.view_direction);
            if (from && to) {
                Vec3 way = pointer.ray.at(*to) - start_pointer_.ray.at(*from);
                if (snap) {
                    way = {snapped(way.x, 0.1F), snapped(way.y, 0.1F), snapped(way.z, 0.1F)};
                }
                amount_ = length(way);
                show(document, changed(translation(way)));
            }
        }
        break;
    case Tool::Turn: {
        // Counter-clockwise on the screen, around an axis that points at the viewer.
        const auto at = mapping.to_screen(centre).value_or(start_pointer_.position);
        const float angle = std::atan2(pointer.position.y - at.y, pointer.position.x - at.x);
        turned_ -= std::remainder(angle - last_angle_, 2.0F * std::numbers::pi_v<float>);
        last_angle_ = angle;
        const Vec3 to_viewer = -mapping.view_direction;
        const Vec3 around = axis_ ? axis_direction(*axis_) : to_viewer;
        float turn = dot(around, to_viewer) < 0.0F ? -turned_ : turned_;
        turn = snap ? snapped(turn, radians(5.0F)) : turn;
        amount_ = number ? radians(*number) : turn;
        show(document,
             changed(translation(centre) * rotation(around, amount_) * translation(-centre)));
        break;
    }
    case Tool::Resize: {
        const auto at = mapping.to_screen(centre).value_or(start_pointer_.position);
        const float before = std::max(distance(start_pointer_.position, at), 8.0F);
        const float factor = distance(pointer.position, at) / before;
        amount_ = number.value_or(snap ? snapped(factor, 0.1F) : factor);
        Vec3 factors{amount_, amount_, amount_};
        if (axis_) {
            factors = {*axis_ == 0 ? amount_ : 1.0F, *axis_ == 1 ? amount_ : 1.0F,
                       *axis_ == 2 ? amount_ : 1.0F};
        }
        show(document, changed(translation(centre) * scaling(factors) * translation(-centre)));
        break;
    }
    case Tool::Extrude: {
        const Vec3 direction = axis_ ? axis_direction(*axis_) : direction_;
        amount_ = along(direction);
        auto made = start_selection_.faces.empty()
                        ? geometry::extrude_edges(*start_mesh_, start_selection_.edges)
                        : geometry::extrude_faces(*start_mesh_, start_selection_.faces);
        if (made) {
            const Vec3 way = transform_direction(to_local_, direction * amount_);
            for (const Index p : made.value().points) {
                made.value().mesh.points[p] = made.value().mesh.points[p] + way;
            }
        }
        show(document, std::move(made));
        break;
    }
    case Tool::Inset:
        amount_ = spread();
        show(document,
             geometry::inset_faces(*start_mesh_, start_selection_.faces, amount_ / stretch));
        break;
    case Tool::Bevel:
        amount_ = spread();
        // Without any width, the new faces would have no area.
        show(document, geometry::bevel_edges(*start_mesh_, start_selection_.edges,
                                             std::max(amount_ / stretch, 0.0001F)));
        break;
    default:
        break;
    }
}

void MeshEditor::follow_loop_cut(const ViewportMapping& mapping, const Pointer& pointer) {
    preview_.clear();
    cut_edge_ = edge_at(mapping, pointer.position, 60.0F);
    if (!cut_edge_) {
        return;
    }
    const Vec3 a = place(cut_edge_->a);
    const Vec3 b = place(cut_edge_->b);
    const float size = length(b - a);
    cut_place_ = 0.5F;
    if (size > 0.0F && cuts_ == 1) {
        const auto along = geometry::closest_on_line(pointer.ray, a, (b - a) * (1.0F / size));
        const float t = std::clamp(along.value_or(size * 0.5F) / size, 0.02F, 0.98F);
        cut_place_ = std::abs(t - 0.5F) < 0.06F ? 0.5F : t; // The middle is easy to hit.
    }
    const auto ring = geometry::edge_ring(*mesh_, *cut_edge_);
    if (ring.edges.size() < 2) {
        cut_edge_.reset();
        return;
    }
    for (int cut = 1; cut <= cuts_; ++cut) {
        const float t =
            cuts_ == 1 ? cut_place_ : static_cast<float>(cut) / static_cast<float>(cuts_ + 1);
        const auto on = [&](std::size_t i) {
            const auto& [from, to] = ring.edges[i % ring.edges.size()];
            return place(from) * (1.0F - t) + place(to) * t;
        };
        for (std::size_t i = 0; i + 1 < ring.edges.size() + (ring.closed ? 1U : 0U); ++i) {
            preview_.emplace_back(on(i), on(i + 1));
        }
    }
}

void MeshEditor::confirm(Document& document) {
    if (tool_ == Tool::LoopCut && cut_edge_) {
        show(document, geometry::loop_cut(*mesh_, *cut_edge_, cuts_, cut_place_));
        if (element_ == Element::Face) {
            element_ = Element::Edge; // The cut can only be selected as edges.
        }
    }
    tool_ = Tool::None;
    preview_.clear();
    document.end_gesture();
}

void MeshEditor::cancel(Document& document) {
    if (tool_ == Tool::None) {
        return;
    }
    tool_ = Tool::None;
    preview_.clear();
    if (mesh_.get() != start_mesh_.get()) {
        document.cancel_gesture();
    }
    document.end_gesture();
    sync(document);
    points_ = start_selection_.points;
    edges_ = start_selection_.edges;
    faces_ = start_selection_.faces;
    remember();
}

std::string MeshEditor::describe() const {
    const std::string on = axis_ ? std::format(" along {}", "XYZ"[*axis_]) : "";
    const std::string exact = typed_.empty() ? "" : std::format("  [{}]", typed_);
    switch (tool_) {
    case Tool::Move:
    case Tool::Extrude:
        return std::format("{} {:.3f} m{}{}", name_of(tool_), amount_, on, exact);
    case Tool::Turn:
        return std::format("Rotate {:.1f}\xC2\xB0{}{}", amount_ / radians(1.0F),
                           axis_ ? std::format(" around {}", "XYZ"[*axis_]) : "", exact);
    case Tool::Resize:
        return std::format("Scale {:.3f}{}{}", amount_, on, exact);
    case Tool::Inset:
    case Tool::Bevel:
        return std::format("{} {:.3f} m{}", name_of(tool_), amount_, exact);
    case Tool::LoopCut:
        return cut_edge_ ? std::format("{} loop cut{}", cuts_, cuts_ == 1 ? "" : "s")
                         : "Loop cut: point at an edge";
    default:
        return "";
    }
}

} // namespace nf::editor
