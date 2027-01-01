// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace nf {

/// The surface of water, simulated as a grid of columns that pull at their neighbours. Ripples
/// run over it, meet and are thrown back by walls.
class RippleField {
  public:
    /// Something that is in the water for one step.
    struct Body {
        Vec2 place; ///< Along the axes of the water, from its middle.
        float radius = 0.0F;
        float volume = 0.0F; ///< Of the part below the surface, in cubic metres.
    };

    /// For water of this size. Larger water has ripples only around its middle, where waves run
    /// out instead of coming back.
    RippleField(Vec2 half_size, bool endless, float depth);

    /// Moves on by a fixed time. Things push away the water that they take the place of.
    void step(std::span<const Body> bodies, float seconds);

    [[nodiscard]] Vec2 half_size() const { return half_size_; }
    [[nodiscard]] std::uint32_t columns() const { return columns_; }
    [[nodiscard]] std::uint32_t rows() const { return rows_; }
    /// Height, slopes along X and Z, and foam. Row by row.
    [[nodiscard]] std::span<const Vec4> points() const { return points_; }
    /// Nothing moves any more.
    [[nodiscard]] bool still() const { return still_; }

  private:
    [[nodiscard]] std::size_t index(std::uint32_t x, std::uint32_t z) const {
        return std::size_t{z} * columns_ + x;
    }

    Vec2 half_size_;
    std::uint32_t columns_ = 0;
    std::uint32_t rows_ = 0;
    float cell_ = 0.1F;
    float pull_ = 0.0F; ///< How strongly neighbours pull, for the usual step.
    float highest_ = 0.5F;
    bool open_ = false; ///< Has no walls.
    bool still_ = true;
    std::vector<float> height_;
    std::vector<float> speed_;
    std::vector<float> taken_; ///< By things, in metres of water.
    std::vector<float> taken_before_;
    std::vector<float> foam_;
    std::vector<Vec4> points_;
};

} // namespace nf
