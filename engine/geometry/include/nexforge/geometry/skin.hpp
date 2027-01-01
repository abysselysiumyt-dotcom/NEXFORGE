// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/poly_mesh.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Meshes that bones bend: how strongly each point follows which bone.
namespace nf::geometry {

inline constexpr std::size_t bones_per_point = 4;
inline constexpr std::size_t max_bones = 256;

/// How strongly one point follows up to four bones. What is missing to a sum of 1 stays with the
/// object itself. The strongest comes first, and unused ones are bone 0 with a weight of 0.
struct PointWeights {
    std::array<std::uint16_t, bones_per_point> bones{};
    std::array<float, bones_per_point> weights{};

    [[nodiscard]] float of(std::uint32_t bone) const;
    [[nodiscard]] float sum() const;
    /// Sets one weight. The other bones make room for it, or share what it gives up. Without
    /// another bone, the object itself gets that.
    void set(std::uint32_t bone, float weight);
    /// Adds without changing the others. The weakest is lost if there are more than four.
    void add(std::uint32_t bone, float weight);
    /// Sorts, forgets what nobody can see, and leaves numbers that are short in a file. Makes
    /// the sum 1 if it is larger, or if `whole`.
    void tidy(bool whole = false);

    friend bool operator==(const PointWeights&, const PointWeights&) = default;
};

/// Points that are connected by triangles.
struct Surface {
    std::vector<Vec3> points;
    std::vector<std::array<std::uint32_t, 3>> triangles;
};
[[nodiscard]] Surface surface_of(const PolyMesh& mesh);

struct BoneLine {
    Vec3 from;
    Vec3 to;
};

/// Weights to begin with. They spread over the surface from the nearest bone like heat, so that
/// joints bend softly and an arm does not pull at the chest.
[[nodiscard]] std::vector<PointWeights> automatic_weights(const Surface& surface,
                                                          std::span<const BoneLine> bones);

/// The weights for a surface that was made by changing another one. Points that stayed keep
/// theirs, and new ones get those of the nearest place.
[[nodiscard]] std::vector<PointWeights>
transfer_weights(const Surface& from, std::span<const PointWeights> weights, const Surface& to);

/// The weights for the points of rounded().
[[nodiscard]] std::vector<PointWeights>
rounded_weights(const PolyMesh& mesh, std::span<const PointWeights> weights, int levels);

/// The matrix that moves a point with these weights.
[[nodiscard]] Mat4 bend_matrix(const PointWeights& weights, std::span<const Mat4> bones);
/// Moves the vertices of a mesh with the bones, as Ray does on the GPU. Every vertex needs its
/// weights. Bones that are missing do not move.
void bend(MeshData& mesh, std::span<const PointWeights> weights, std::span<const Mat4> bones);

struct Brush {
    enum class Mode { Add, Subtract, Set, Smooth } mode = Mode::Add;
    Vec3 centre;
    float radius = 0.2F;
    float strength = 0.5F; ///< From 0 to 1, in the middle. Less towards the rim.
    float value = 1.0F;    ///< For Mode::Set.
};
/// Which points are connected, for smoothing. Points at the same place count as one.
class Neighbours {
  public:
    explicit Neighbours(const Surface& surface);
    [[nodiscard]] std::span<const std::uint32_t> of(std::uint32_t point) const;

  private:
    std::vector<std::uint32_t> first_;
    std::vector<std::uint32_t> list_;
};
/// Paints once. `places` is where the points are now, in the space of the brush, and only
/// points that are `reachable` change, or all if that is empty. Returns whether any did.
bool paint(std::vector<PointWeights>& weights, std::uint32_t bone, const Brush& brush,
           std::span<const Vec3> places, const Neighbours& neighbours,
           const std::vector<bool>& reachable);

} // namespace nf::geometry
