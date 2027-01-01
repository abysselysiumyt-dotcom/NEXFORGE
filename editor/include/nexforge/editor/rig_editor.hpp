// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"
#include "nexforge/editor/gizmo.hpp"
#include "nexforge/scene/skin.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nf::editor {

/// Gives an object bones, and says which of them each point follows.
///
/// What is selected decides about everything: an object, or one of its bones. It has no interface
/// code, so tests can rig without a window.
class RigEditor {
  public:
    enum class Mode {
        Build, ///< The object is at rest, while its bones are placed.
        Pose,  ///< Bones bend it.
        Paint, ///< The same, and a brush changes the weights.
    };
    /// Finds the points that have weights. See skin_surface().
    using SurfaceFinder =
        std::function<std::optional<geometry::Surface>(const scene::Scene&, scene::Entity)>;
    explicit RigEditor(SurfaceFinder finder) : finder_(std::move(finder)) {}

    /// Notices what is selected, and changes from outside such as undo. Call in every frame.
    void sync(const Document& document);
    /// Not valid if nothing is selected that could have bones.
    [[nodiscard]] scene::EntityId object() const { return object_; }
    /// The bone that is selected, or the last one while painting.
    [[nodiscard]] scene::EntityId bone() const { return bone_; }
    /// All bones of the object, parents first.
    [[nodiscard]] const std::vector<scene::EntityId>& bones() const { return bones_; }
    [[nodiscard]] Mode mode() const { return mode_; }
    /// Bones were connected with the object.
    [[nodiscard]] bool bound() const { return bound_; }
    [[nodiscard]] std::size_t point_count() const { return surface_ ? surface_->points.size() : 0; }

    /// Changing to Build puts all bones back to rest. Leaving it makes the place where they are
    /// then the new rest.
    [[nodiscard]] Status set_mode(Document& document, Mode mode);

    // --- Building

    /// Adds a ready-made skeleton that fits the object.
    [[nodiscard]] Status add_skeleton(Document& document, scene::Skeleton kind, int links = 4);
    /// Removes all bones and weights.
    [[nodiscard]] Status remove_skeleton(Document& document);
    /// Adds a bone at the end of the selected one, which goes to `tip` in the world. Without a
    /// tip, it is like the selected one. Without a selected one, it is the first of a skeleton.
    [[nodiscard]] Status add_bone(Document& document, std::optional<Vec3> tip = std::nullopt);
    /// Removes the selected one. Its children stay, and hang below its parent.
    [[nodiscard]] Status remove_bone(Document& document);
    /// Makes the right side like the left one: bones with names that end in ".L" and ".R".
    [[nodiscard]] Status mirror_bones(Document& document);
    /// Cuts all faces of a shape into smaller ones, since it can only bend at its points.
    [[nodiscard]] Status refine(Document& document);
    /// Connects the bones with the object, with weights to begin with. Then it can be posed.
    [[nodiscard]] Status bind(Document& document);

    /// A place where bones begin or end.
    struct Joint {
        Vec3 place; ///< In the world.
        std::vector<scene::EntityId> begin;
        std::vector<scene::EntityId> end;
    };
    [[nodiscard]] std::vector<Joint> joints(const scene::Scene& scene) const;
    /// Moves one joint to a place in the world. The other ends of its bones stay. With
    /// `mirror`, the joint on the other side does the same.
    [[nodiscard]] Status move_joint(Document& document, const Joint& joint, Vec3 place);
    /// Left and right do the same, for joints and for the brush.
    bool mirror = true;

    // --- Posing

    /// Puts all bones back. Bones that are animated get keys for that.
    [[nodiscard]] Status rest_pose(Document& document);

    // --- Painting

    geometry::Brush::Mode brush = geometry::Brush::Mode::Add;
    float radius = 40.0F; ///< On the screen, in pixels.
    float strength = 0.5F;
    float value = 1.0F;
    bool through = false; ///< Also paints what looks away from the camera.

    /// The place of the selected bone among those with weights. Nothing if it has none.
    [[nodiscard]] std::optional<std::uint32_t> weight_number(const scene::Scene& scene) const;
    /// Begins at a place in the world.
    [[nodiscard]] Status begin_stroke(Document& document, const ViewportMapping& mapping,
                                      Vec3 centre, geometry::Brush::Mode with);
    /// Goes on there. Paints along the way in small steps.
    [[nodiscard]] Status stroke(Document& document, const ViewportMapping& mapping, Vec3 centre);
    void end_stroke() { stroke_.reset(); }
    [[nodiscard]] bool painting() const { return stroke_.has_value(); }
    /// Evens out the weights of all bones everywhere.
    [[nodiscard]] Status smooth_all(Document& document);

  private:
    struct Stroke {
        geometry::Brush::Mode mode;
        Vec3 last; ///< In the world.
    };
    /// Where a bone begins and ends in the world.
    struct Ends {
        Vec3 from;
        Vec3 to;
    };
    [[nodiscard]] Status need_object() const;
    [[nodiscard]] Status dab(Document& document, const ViewportMapping& mapping, Vec3 centre);
    [[nodiscard]] std::vector<geometry::BoneLine> rest_lines(const scene::Scene& scene) const;
    /// The change that puts bones somewhere, while all others stay where they are.
    [[nodiscard]] std::optional<SceneEdit>
    place(const scene::Scene& scene,
          const std::vector<std::pair<scene::EntityId, Ends>>& ends) const;
    /// The bone with the same name on the other side. Not valid if there is none.
    [[nodiscard]] scene::EntityId counterpart(const scene::Scene& scene, scene::EntityId id) const;
    [[nodiscard]] Status commit(Document& document, std::vector<geometry::PointWeights> weights,
                                const std::string& label) const;
    /// For each point, the one at the same place on the other side, or its own number.
    [[nodiscard]] const std::vector<std::uint32_t>& mirrored_points();

    SurfaceFinder finder_;
    scene::EntityId object_;
    scene::EntityId bone_;
    std::vector<scene::EntityId> bones_;
    Mode mode_ = Mode::Build;
    bool bound_ = false;
    std::optional<geometry::Surface> surface_;
    /// What the surface belongs to.
    std::pair<scene::EntityId, scene::MeshRef> surface_of_;
    std::optional<AssetId> surface_model_;
    std::optional<geometry::Neighbours> neighbours_;
    std::vector<std::uint32_t> mirrored_;
    std::optional<Stroke> stroke_;
};

/// The name for the other side: "Hand.L" and "Hand.R". Empty for names without a side.
[[nodiscard]] std::string other_side(std::string_view name);

} // namespace nf::editor
