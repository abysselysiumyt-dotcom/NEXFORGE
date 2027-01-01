// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace nf::physics {

struct Pose {
    Vec3 position;
    Quat rotation;
};

/// What a body is solid with.
struct Collider {
    enum class Type {
        Box,
        Sphere,
        Hull, ///< The tightest shape without dents around some points.
        Mesh, ///< Exactly these triangles, seen from their front. Only for fixed bodies.
    } type = Type::Box;
    Pose pose;      ///< In the body.
    Vec3 half_size; ///< Of a box.
    float radius = 0.0F;
    std::vector<Vec3> points;
    std::vector<std::uint32_t> indices; ///< Three for each triangle of a mesh.
};

struct BodyDesc {
    bool moving = false;
    /// Goes only where move() sends it, and pushes everything out of its way.
    bool driven = false;
    Pose pose;
    std::vector<Collider> colliders; ///< At least one.
    float mass = 1.0F;               ///< In kilograms. Must be positive.
    float friction = 0.5F;           ///< 0 is ice. Two bodies use the geometric mean.
    float bounce = 0.0F;             ///< 1 bounces back as fast. Two bodies use the larger one.
};

struct BodyTag;
using BodyHandle = Handle<BodyTag>;

/// Water around a body, or another liquid.
struct Fluid {
    Vec3 surface; ///< A place on its surface, near the body.
    Vec3 normal{0.0F, 1.0F, 0.0F};
    Vec3 velocity;           ///< Of the water there.
    float density = 1000.0F; ///< In kilograms per cubic metre.
};

/// A world with gravity along -Y, in metres, kilograms and seconds.
///
/// The same bodies, added in the same order and moved by the same steps, always give the
/// same result, on Windows and on Linux.
class World {
  public:
    [[nodiscard]] static Result<std::unique_ptr<World>> create();

    World(const World&) = delete;
    World& operator=(const World&) = delete;
    ~World();

    [[nodiscard]] Result<BodyHandle> add(const BodyDesc& desc);
    /// Sends a driven body to a place, where it arrives after the next step of this length.
    void move(BodyHandle body, const Pose& pose, float seconds);
    /// Puts a driven body somewhere else at once, without pushing anything on the way.
    void place(BodyHandle body, const Pose& pose);
    /// Moves everything on by a fixed time, which should be about 1/60 s.
    void step(float seconds);

    // The body must exist.
    [[nodiscard]] Pose pose(BodyHandle body) const;
    [[nodiscard]] Vec3 velocity(BodyHandle body) const;
    void set_velocity(BodyHandle body, Vec3 velocity);
    /// How much room it takes, in cubic metres. 0 for the shape of a mesh.
    [[nodiscard]] float volume(BodyHandle body) const;
    /// How much of that is below this surface.
    [[nodiscard]] float volume_below(BodyHandle body, const Fluid& fluid) const;
    /// Lets the fluid carry a moving body and slow it down, in the next step of this length. It
    /// wakes up if `wake`. Gives volume_below().
    float float_in(BodyHandle body, const Fluid& fluid, float seconds, bool wake);
    /// It has come to rest, and costs nothing until something touches it.
    [[nodiscard]] bool sleeping(BodyHandle body) const;

  private:
    class Impl;
    explicit World(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

inline constexpr float gravity = 9.81F;

} // namespace nf::physics
