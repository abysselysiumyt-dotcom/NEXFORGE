// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/model/model.hpp"
#include "nexforge/physics/world.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene/water.hpp"
#include "nexforge/scene_physics/ripple_field.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nf {

/// Plays a scene: animations run, and things fall and collide. It works on a copy, so the original
/// scene stays as it is.
///
/// Entities with a body are solid in the form of their shape and model. A fixed body below a
/// moving one becomes a part of it. Entities without a body are not solid, and follow their
/// parents.
///
/// Water carries moving bodies if they are lighter, and slows them down. They make ripples.
///
/// An animated entity with a fixed body pushes others, like a lift or a door. So do fixed ones
/// below an animated parent. A moving body follows physics instead of its animation.
class ScenePlayer {
  public:
    /// Gives null for a model that cannot be loaded.
    using ModelFinder = std::function<const model::Model*(AssetId)>;

    /// The time between two steps of the simulation. It does not depend on how fast
    /// pictures are drawn, or else scenes would behave differently on each computer.
    static constexpr float step_seconds = 1.0F / 60.0F;

    [[nodiscard]] static Result<std::unique_ptr<ScenePlayer>> create(const scene::Scene& scene,
                                                                     const ModelFinder& models);

    ScenePlayer(const ScenePlayer&) = delete;
    ScenePlayer& operator=(const ScenePlayer&) = delete;

    /// Call it for every picture, with the time since the last one. A computer that is too
    /// slow plays in slow motion.
    void advance(float seconds);
    /// Makes exactly one step, for looking closely while paused.
    void step();

    /// The scene at this moment. Between two steps, moving things are in between as well.
    [[nodiscard]] const scene::Scene& scene() const { return scene_; }
    /// Of the simulation, in seconds.
    [[nodiscard]] double time() const { return static_cast<double>(steps_) * step_seconds; }
    /// Of all water that has them. Valid until the next step.
    [[nodiscard]] std::vector<scene::Ripples> ripples() const;
    [[nodiscard]] std::size_t moving_count() const { return moving_.size(); }
    /// What does not work as the author may expect, in words for the user.
    [[nodiscard]] const std::vector<std::string>& warnings() const { return warnings_; }

  private:
    struct Moving {
        scene::Entity entity;
        physics::BodyHandle body;
        Vec3 scale; ///< In the world.
        physics::Pose before;
        physics::Pose now;
    };
    /// A body that follows an animation.
    struct Driven {
        scene::Entity entity;
        physics::BodyHandle body;
    };
    struct Water {
        scene::Entity entity;
        std::optional<RippleField> ripples;
        std::vector<RippleField::Body> bodies; ///< What is in it in this step.
    };
    struct Plan;

    ScenePlayer(scene::Scene scene, std::unique_ptr<physics::World> world)
        : scene_(std::move(scene)), world_(std::move(world)) {}
    [[nodiscard]] Status build(const ModelFinder& models);
    void simulate();
    void simulate_water();
    /// Puts the entities between the last two steps. At 1 they are at the last one.
    void show(float fraction);
    /// Where a body belongs, given its entity. Nothing if that is scaled to zero.
    [[nodiscard]] std::optional<scene::Transform> place_of(scene::Entity entity) const;

    scene::Scene scene_;
    std::unique_ptr<physics::World> world_;
    std::vector<Moving> moving_; ///< Parents come before their children.
    std::vector<Driven> driven_;
    std::vector<Water> waters_;
    std::vector<std::string> warnings_;
    std::uint64_t steps_ = 0;
    float left_over_ = 0.0F; ///< Time that was too short for another step.
};

} // namespace nf
