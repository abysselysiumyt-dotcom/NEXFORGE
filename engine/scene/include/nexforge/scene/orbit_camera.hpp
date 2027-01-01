// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

namespace nf::scene {

/// A camera that circles around a point, as in modelling programs.
class OrbitCamera {
  public:
    static constexpr float vertical_fov = radians(45.0F);
    static constexpr float near_plane = 0.01F;
    static constexpr float min_distance = 0.05F;
    static constexpr float max_distance = 10000.0F;
    /// Just short of straight up and down, where "up" would be undefined.
    static constexpr float max_pitch = radians(89.0F);

    /// Yaw turns the camera around the vertical axis; at 0 it looks along -Z.
    /// Positive pitch is above the target.
    OrbitCamera(Vec3 target, float distance, float yaw, float pitch);

    /// Turns by these angles. Pitch stops at the poles.
    void orbit(float yaw_change, float pitch_change);

    /// Moves so that the point under a dragged cursor follows it. The drag is in
    /// fractions of the viewport's height, positive to the right and down.
    void pan(float right, float down);

    /// Moves the camera and its target together, in metres along the directions that the
    /// camera sees as right, up and forward. Up is always the world's up.
    void fly(float right, float up, float forward);

    /// Turns the head: like orbit(), but the camera stays in place and the target moves.
    void look(float yaw_change, float pitch_change);

    /// Positive steps move closer. Each step changes the distance by the same
    /// proportion, so it feels equal for small and large scenes.
    void zoom(float steps);

    void set_target(Vec3 target) { target_ = target; }
    /// Stays within the limits above.
    void set_distance(float distance);

    [[nodiscard]] Vec3 target() const { return target_; }
    [[nodiscard]] float distance() const { return distance_; }
    [[nodiscard]] Vec3 position() const;
    [[nodiscard]] Mat4 view() const;
    /// World to clip space. `aspect` is width divided by height.
    [[nodiscard]] Mat4 view_projection(float aspect) const;

    /// The direction from position() to a point on the screen, given in clip space: from -1
    /// to 1, with +Y down.
    [[nodiscard]] Vec3 ray_direction(float x, float y, float aspect) const;

  private:
    /// Unit vector from the target to the camera.
    [[nodiscard]] Vec3 back() const;

    Vec3 target_;
    float distance_;
    float yaw_;
    float pitch_;
};

} // namespace nf::scene
