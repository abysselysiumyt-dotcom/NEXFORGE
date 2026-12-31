// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "vulkan/device.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace nf::ray::vulkan {

/// How long each part took. Each time was taken at the end of its part. The part before the
/// first time, and all without a name, count for nobody.
[[nodiscard]] std::array<float, gpu_part_count>
part_times(std::span<const std::uint64_t> ticks, std::span<const std::optional<GpuPart>> parts,
           GpuClock clock);

/// Notes when the GPU reaches the end of each part of a frame, and counts what is drawn.
class Profiler {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Profiler>> create(const Device& device);

    Profiler(const Profiler&) = delete;
    Profiler& operator=(const Profiler&) = delete;
    /// The GPU must be idle.
    ~Profiler();

    /// Call first in a frame, outside of rendering. The GPU must be done with the last frame
    /// that had this index.
    void begin(VkCommandBuffer commands, std::size_t frame);
    /// Everything since the last call belongs to this part, or to none of them.
    void mark(VkCommandBuffer commands, std::optional<GpuPart> part);
    void count(std::uint32_t indices, std::uint32_t instances = 1) {
        ++now().draws;
        now().triangles += std::uint64_t{indices / 3} * instances;
    }

    /// Adds what was found out about the last frame with this index, which must be finished.
    void read(std::size_t frame, FrameReport& report) const;

  private:
    /// Enough for eight pictures in a frame. Later parts are not measured.
    static constexpr std::uint32_t capacity = 64;
    struct Frame {
        VkQueryPool pool = VK_NULL_HANDLE; ///< Null if this GPU has no clock.
        std::vector<std::optional<GpuPart>> parts;
        std::uint32_t draws = 0;
        std::uint64_t triangles = 0;
    };
    explicit Profiler(const Device& device) : device_(device) {}
    [[nodiscard]] Frame& now() { return frames_.at(current_); }

    const Device& device_;
    std::array<Frame, frames_in_flight> frames_;
    std::size_t current_ = 0;
};

} // namespace nf::ray::vulkan
