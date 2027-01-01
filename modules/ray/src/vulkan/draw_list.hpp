// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/atmosphere.hpp"
#include "vulkan/culling.hpp"
#include "vulkan/material_store.hpp"
#include "vulkan/mesh_store.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace nf::ray::vulkan {

/// A DrawItem whose parts have been looked up.
struct ResolvedDraw {
    const GpuMesh* mesh = nullptr;
    const GpuMaterial* material = nullptr;
    const DrawItem* item = nullptr;
};

/// Objects that only differ in what the shaders read about them, so that one command draws
/// them all.
struct Batch {
    const GpuMesh* mesh = nullptr;
    const GpuMaterial* material = nullptr;
    bool mirrored = false; ///< Its triangles are turned around.
    bool double_sided = false;
    bool holes = false; ///< Points are left out where the material is transparent.
    bool lit = true;
    bool casts = true;        ///< Shadows.
    bool transparent = false; ///< Drawn after the others, from back to front.
    std::uint32_t first = 0;  ///< In DrawLists::numbers.
    std::uint32_t count = 0;

    [[nodiscard]] bool same_state(const Batch& other) const {
        return mesh == other.mesh && material == other.material && mirrored == other.mirrored &&
               double_sided == other.double_sided && holes == other.holes && lit == other.lit &&
               casts == other.casts;
    }
};

/// What the passes of one picture draw.
struct DrawLists {
    std::vector<Batch> visible;
    std::vector<Batch> transparent; ///< The farthest first.
    std::array<std::vector<Batch>, cascade_count> shadows;
};

/// Sorts the objects of all pictures of a frame into batches, and leaves out what cannot be
/// seen.
class DrawListBuilder {
  public:
    /// `cascades` may be null.
    [[nodiscard]] DrawLists add(std::span<const ResolvedDraw> draws, const Mat4& clip_from_world,
                                const std::array<Cascade, cascade_count>* cascades);

    /// The objects that are in any list, over all pictures.
    [[nodiscard]] const std::vector<const ResolvedDraw*>& objects() const { return objects_; }
    /// For each instance that is drawn, the number of its object in objects().
    [[nodiscard]] const std::vector<std::uint32_t>& numbers() const { return numbers_; }

  private:
    std::vector<const ResolvedDraw*> objects_;
    std::vector<std::uint32_t> numbers_;
};

} // namespace nf::ray::vulkan
