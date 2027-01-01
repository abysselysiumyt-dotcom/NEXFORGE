// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/orbit_camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace nf::scene {
namespace {

constexpr Vec3 world_up{0.0F, 1.0F, 0.0F};

} // namespace

OrbitCamera::OrbitCamera(Vec3 target, float distance, float yaw, float pitch)
    : target_(target), distance_(std::clamp(distance, min_distance, max_distance)), yaw_(yaw),
      pitch_(std::clamp(pitch, -max_pitch, max_pitch)) {}

void OrbitCamera::orbit(float yaw_change, float pitch_change) {
    // Kept within one turn, so that precision does not degrade over time.
    yaw_ = std::remainder(yaw_ + yaw_change, 2.0F * std::numbers::pi_v<float>);
    pitch_ = std::clamp(pitch_ + pitch_change, -max_pitch, max_pitch);
}

void OrbitCamera::pan(float right, float down) {
    const Vec3 camera_right = normalise(cross(world_up, back()));
    const Vec3 camera_up = cross(back(), camera_right);
    const float visible_height = 2.0F * distance_ * std::tan(vertical_fov * 0.5F);
    target_ = target_ + (camera_up * down - camera_right * right) * visible_height;
}

void OrbitCamera::fly(float right, float up, float forward) {
    const Vec3 camera_right = normalise(cross(world_up, back()));
    target_ = target_ + camera_right * right + world_up * up - back() * forward;
}

void OrbitCamera::look(float yaw_change, float pitch_change) {
    const Vec3 eye = position();
    orbit(yaw_change, pitch_change);
    target_ = eye - back() * distance_;
}

void OrbitCamera::set_distance(float distance) {
    distance_ = std::clamp(distance, min_distance, max_distance);
}

void OrbitCamera::zoom(float steps) {
    distance_ = std::clamp(distance_ * std::pow(0.9F, steps), min_distance, max_distance);
}

Vec3 OrbitCamera::back() const {
    return {std::cos(pitch_) * std::sin(yaw_), std::sin(pitch_), std::cos(pitch_) * std::cos(yaw_)};
}

Vec3 OrbitCamera::position() const { return target_ + back() * distance_; }

Mat4 OrbitCamera::view() const { return look_at(position(), target_, world_up); }

Mat4 OrbitCamera::view_projection(float aspect) const {
    return perspective(vertical_fov, aspect, near_plane) * view();
}

Vec3 OrbitCamera::ray_direction(float x, float y, float aspect) const {
    const float half_height = std::tan(vertical_fov * 0.5F);
    const Vec3 right = normalise(cross(world_up, back()));
    const Vec3 up = cross(back(), right);
    return normalise(right * (x * half_height * aspect) - up * (y * half_height) - back());
}

} // namespace nf::scene
