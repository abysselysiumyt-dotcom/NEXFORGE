// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"
#include "nexforge/editor/gizmo.hpp"
#include "nexforge/geometry/mesh_tools.hpp"

#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nf::editor {

/// Models the shape of one entity: selects its points, edges and faces and changes them.
///
/// It has no interface code, so tests can model without a window. The keys and the names of
/// the tools are those of Blender, which many people know.
class MeshEditor {
  public:
    enum class Element { Point, Edge, Face };
    /// Tools that follow the pointer until they are confirmed or cancelled.
    enum class Tool { None, Move, Turn, Resize, Extrude, Inset, Bevel, LoopCut, Handles };
    /// Tools that act at once.
    enum class Action { Subdivide, Fill, Merge, MergeClose, Delete, Dissolve, Flip };

    /// Starts modeling. A built-in shape stays one until something is changed.
    [[nodiscard]] Status enter(const Document& document, scene::EntityId id);
    /// Cancels a running tool.
    void leave(Document& document);
    [[nodiscard]] bool active() const { return id_.valid(); }
    [[nodiscard]] scene::EntityId entity() const { return id_; }
    /// Notices changes from outside, such as undo. Call in every frame. Leaves when the shape is
    /// gone.
    void sync(const Document& document);

    // --- Selecting

    [[nodiscard]] Element element() const { return element_; }
    /// Keeps what fits: the points of an edge, and the faces between points.
    void set_element(Element element);
    [[nodiscard]] const geometry::PolyMesh& mesh() const { return *mesh_; }
    [[nodiscard]] const geometry::EdgeMap& edges() const { return *edge_map_; }
    [[nodiscard]] const geometry::PointSet& points() const { return points_; }
    [[nodiscard]] const geometry::EdgeSet& selected_edges() const { return edges_; }
    [[nodiscard]] const geometry::FaceSet& faces() const { return faces_; }
    [[nodiscard]] bool any_selected() const { return !points_.empty(); }

    /// Selects what is at the pointer. With `add`, it is added or taken away. With `loop`, the
    /// whole line of edges. Clicking at nothing selects nothing.
    void click(const ViewportMapping& mapping, const Pointer& pointer, bool add, bool loop);
    /// Everything between two corners on the screen.
    void select_box(const ViewportMapping& mapping, Vec2 from, Vec2 to, bool add);
    void select_all();
    void select_nothing();
    void invert_selection();
    /// Everything that is connected to the selection.
    void select_connected();

    /// Also show and select what is behind something.
    bool see_through = false;
    struct Visible {
        std::vector<bool> points;
        std::vector<bool> edges; ///< Like edges().all().
        std::vector<bool> faces;
    };
    /// What the camera sees of the mesh. Remembered until something moves.
    [[nodiscard]] const Visible& visible(const ViewportMapping& mapping);

    // --- Changing

    /// Fails with a hint for the user if the selection does not fit.
    [[nodiscard]] Status apply(Document& document, Action action);
    [[nodiscard]] Status begin(Document& document, Tool tool, const ViewportMapping& mapping,
                               const Pointer& pointer);
    [[nodiscard]] Tool running() const { return tool_; }
    /// Call in every frame while a tool runs. Not for Tool::Handles.
    void update(Document& document, const ViewportMapping& mapping, const Pointer& pointer,
                bool snap);
    /// For Tool::Handles: how everything selected changes, in world space.
    void transform(Document& document, const Mat4& change);
    /// Only along this world axis: 0 for X, 1 for Y, 2 for Z. The same one again frees it.
    void lock_axis(int axis);
    [[nodiscard]] std::optional<int> locked_axis() const { return axis_; }
    /// A digit, a point or a minus: the user types an exact amount.
    void type(char character);
    void erase_typed();
    /// More or fewer loop cuts.
    void change_cuts(int by);
    void confirm(Document& document);
    void cancel(Document& document);

    /// What the running tool does right now, for example "Extrude 0.25 m along Y".
    [[nodiscard]] std::string describe() const;
    /// Where a loop cut would go, as lines in world space.
    [[nodiscard]] const std::vector<std::pair<Vec3, Vec3>>& preview() const { return preview_; }

    [[nodiscard]] const Mat4& world() const { return world_; }
    /// The middle of the selection in world space.
    [[nodiscard]] Vec3 centre() const;

  private:
    struct Selection {
        geometry::PointSet points;
        geometry::EdgeSet edges;
        geometry::FaceSet faces;
    };
    void use(scene::MeshRef mesh);
    void select(geometry::PointSet points, geometry::EdgeSet edges, geometry::FaceSet faces);
    /// From the kind of element that is being selected to the others.
    void complete_selection();
    void remember();
    [[nodiscard]] Status commit(Document& document, geometry::Modeled made,
                                const std::string& label);
    [[nodiscard]] std::optional<geometry::Edge> edge_at(const ViewportMapping& mapping,
                                                        Vec2 position, float within);
    [[nodiscard]] std::optional<std::uint32_t> face_at(const geometry::Ray& ray) const;
    [[nodiscard]] Vec3 place(std::uint32_t point) const {
        return transform_point(world_, mesh_->points[point]);
    }
    [[nodiscard]] std::optional<float> typed() const;
    void follow_loop_cut(const ViewportMapping& mapping, const Pointer& pointer);
    [[nodiscard]] geometry::Modeled changed(const Mat4& change) const;
    void show(Document& document, Result<geometry::Modeled> made);

    scene::EntityId id_;
    scene::MeshRef mesh_;
    std::optional<geometry::EdgeMap> edge_map_;
    Mat4 world_;
    Mat4 to_local_;
    Element element_ = Element::Face;
    geometry::PointSet points_;
    geometry::EdgeSet edges_;
    geometry::FaceSet faces_;
    /// What was selected in each version of the mesh, so that undo brings that back too.
    std::deque<std::pair<scene::MeshRef, Selection>> remembered_;

    Visible visible_;
    std::optional<std::pair<Vec3, bool>> seen_from_;

    // --- The running tool. Always worked out from the start, so that errors do not add up.
    Tool tool_ = Tool::None;
    scene::MeshRef start_mesh_;
    Selection start_selection_;
    Pointer start_pointer_;
    Vec3 start_centre_;
    Vec3 direction_; ///< In which to extrude, in world space.
    std::optional<int> axis_;
    std::string typed_;
    float amount_ = 0.0F;
    float last_angle_ = 0.0F;
    float turned_ = 0.0F;
    int cuts_ = 1;
    float cut_place_ = 0.5F;
    std::optional<geometry::Edge> cut_edge_;
    std::vector<std::pair<Vec3, Vec3>> preview_;
};

} // namespace nf::editor
