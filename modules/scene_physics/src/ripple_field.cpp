// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_physics/ripple_field.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace nf {
namespace {

constexpr float smallest_cell = 0.08F;
constexpr float largest_cell = 0.25F;
constexpr float most_cells = 160.0F;

} // namespace

RippleField::RippleField(Vec2 half_size, bool endless, float depth) {
    const float largest = largest_cell * most_cells * 0.5F;
    open_ = endless || std::max(half_size.x, half_size.y) > largest;
    half_size_ = endless ? Vec2{largest, largest}
                         : Vec2{std::clamp(half_size.x, 0.1F, largest),
                                std::clamp(half_size.y, 0.1F, largest)};
    cell_ = std::max(smallest_cell, 2.0F * std::max(half_size_.x, half_size_.y) / most_cells);
    const auto cells = [&](float half) {
        return static_cast<std::uint32_t>(std::clamp(2.0F * half / cell_, 4.0F, most_cells));
    };
    columns_ = cells(half_size_.x);
    rows_ = cells(half_size_.y);
    // How fast ripples run. Faster ones would need smaller steps.
    const float speed =
        std::min({std::sqrt(9.81F * std::max(depth, 0.02F)), 2.5F, 0.6F * cell_ * 60.0F});
    pull_ = speed * speed / (cell_ * cell_);
    highest_ = std::clamp(depth * 0.4F, 0.02F, 0.5F);
    const std::size_t count = std::size_t{columns_} * rows_;
    height_.resize(count);
    speed_.resize(count);
    taken_.resize(count);
    taken_before_.resize(count);
    foam_.resize(count);
    points_.resize(count);
}

void RippleField::step(std::span<const Body> bodies, float seconds) {
    if (still_ && bodies.empty()) {
        return;
    }
    const float width = 2.0F * half_size_.x / static_cast<float>(columns_);
    const float length = 2.0F * half_size_.y / static_cast<float>(rows_);
    std::swap(taken_, taken_before_);
    std::ranges::fill(taken_, 0.0F);
    for (const Body& body : bodies) {
        const float radius = std::max(body.radius, 1.5F * cell_);
        // The volume below (1 - r²)² is a third of that of the cylinder around it.
        const float middle = body.volume * 3.0F / (std::numbers::pi_v<float> * radius * radius);
        const auto range = [&](float at, float half, float size, std::uint32_t count) {
            const float low = (at - radius + half) / size;
            const float high = (at + radius + half) / size;
            const auto limit = static_cast<float>(count);
            return std::pair{static_cast<std::uint32_t>(std::clamp(low, 0.0F, limit)),
                             static_cast<std::uint32_t>(std::clamp(high + 1.0F, 0.0F, limit))};
        };
        const auto [first_x, last_x] = range(body.place.x, half_size_.x, width, columns_);
        const auto [first_z, last_z] = range(body.place.y, half_size_.y, length, rows_);
        for (std::uint32_t z = first_z; z < last_z; ++z) {
            for (std::uint32_t x = first_x; x < last_x; ++x) {
                const float dx =
                    (static_cast<float>(x) + 0.5F) * width - half_size_.x - body.place.x;
                const float dz =
                    (static_cast<float>(z) + 0.5F) * length - half_size_.y - body.place.y;
                const float inside = 1.0F - (dx * dx + dz * dz) / (radius * radius);
                if (inside > 0.0F) {
                    taken_[index(x, z)] += middle * inside * inside;
                }
            }
        }
    }

    // Waves run out of open water instead of coming back from its edge.
    const auto edge = [this](std::uint32_t at, std::uint32_t count) {
        constexpr float band = 16.0F;
        const auto near = static_cast<float>(std::min(at, count - 1 - at));
        return open_ ? std::min(near / band, 1.0F) : 1.0F;
    };
    const float slower = std::exp(-0.35F * seconds);
    const float fading = std::exp(-0.7F * seconds);
    for (std::uint32_t z = 0; z < rows_; ++z) {
        for (std::uint32_t x = 0; x < columns_; ++x) {
            const std::size_t i = index(x, z);
            // A wall is like a mirror: behind it, the water is as high as before it.
            const float here = height_[i];
            const float pulled = height_[x > 0 ? i - 1 : i] +
                                 height_[x + 1 < columns_ ? i + 1 : i] +
                                 height_[z > 0 ? i - columns_ : i] +
                                 height_[z + 1 < rows_ ? i + columns_ : i] - 4.0F * here;
            speed_[i] = (speed_[i] + pulled * pull_ * seconds) * slower *
                        (0.85F + 0.15F * edge(x, columns_) * edge(z, rows_));
        }
    }
    float largest = 0.0F;
    for (std::size_t i = 0; i < height_.size(); ++i) {
        // Much of the water escapes downwards, so only a part shows.
        constexpr float shown = 0.8F;
        const float pushed = (taken_[i] - taken_before_[i]) * shown;
        height_[i] =
            std::clamp((height_[i] + speed_[i] * seconds) * 0.999F + pushed, -highest_, highest_);
        foam_[i] = std::min(
            foam_[i] * fading +
                std::max(std::abs(pushed) * 2.5F + std::abs(speed_[i]) * 0.02F - 0.025F, 0.0F),
            1.0F);
        largest = std::max({largest, std::abs(height_[i]), std::abs(speed_[i]), foam_[i] * 0.05F});
    }
    still_ = bodies.empty() && largest < 2e-4F;
    for (std::uint32_t z = 0; z < rows_; ++z) {
        for (std::uint32_t x = 0; x < columns_; ++x) {
            const std::size_t i = index(x, z);
            const float right = height_[x + 1 < columns_ ? i + 1 : i];
            const float left = height_[x > 0 ? i - 1 : i];
            const float after = height_[z + 1 < rows_ ? i + columns_ : i];
            const float before = height_[z > 0 ? i - columns_ : i];
            points_[i] = {height_[i], (right - left) / (2.0F * width),
                          (after - before) / (2.0F * length), foam_[i]};
        }
    }
}

} // namespace nf
