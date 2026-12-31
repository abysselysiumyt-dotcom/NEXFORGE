// SPDX-License-Identifier: Apache-2.0
#include "vulkan/profiler.hpp"

#include <algorithm>
#include <numeric>

namespace nf::ray::vulkan {

std::array<float, gpu_part_count> part_times(std::span<const std::uint64_t> ticks,
                                             std::span<const std::optional<GpuPart>> parts,
                                             GpuClock clock) {
    const std::uint64_t mask =
        clock.valid_bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << clock.valid_bits) - 1;
    std::array<float, gpu_part_count> times{};
    for (std::size_t i = 1; i < std::min(ticks.size(), parts.size()); ++i) {
        if (parts[i]) {
            // Without the mask, a clock that started anew would give an enormous time.
            const std::uint64_t passed = (ticks[i] - ticks[i - 1]) & mask;
            times.at(static_cast<std::size_t>(*parts[i])) +=
                static_cast<float>(passed) * clock.nanoseconds_per_tick * 1e-6F;
        }
    }
    return times;
}

Result<std::unique_ptr<Profiler>> Profiler::create(const Device& device) {
    std::unique_ptr<Profiler> profiler(new Profiler(device));
    if (device.gpu().clock.valid_bits == 0) {
        return profiler; // Then only the drawing is counted.
    }
    for (Frame& frame : profiler->frames_) {
        VkQueryPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = capacity;
        NF_RETURN_IF_ERROR(
            check(device.vk().vkCreateQueryPool(device.handle(), &info, nullptr, &frame.pool),
                  "vkCreateQueryPool"));
    }
    return profiler;
}

Profiler::~Profiler() {
    for (const Frame& frame : frames_) {
        device_.vk().vkDestroyQueryPool(device_.handle(), frame.pool, nullptr);
    }
}

void Profiler::begin(VkCommandBuffer commands, std::size_t frame) {
    current_ = frame;
    now().parts.clear();
    now().draws = 0;
    now().triangles = 0;
    if (now().pool != VK_NULL_HANDLE) {
        device_.vk().vkCmdResetQueryPool(commands, now().pool, 0, capacity);
    }
    mark(commands, std::nullopt);
}

void Profiler::mark(VkCommandBuffer commands, std::optional<GpuPart> part) {
    Frame& frame = now();
    if (frame.pool == VK_NULL_HANDLE || frame.parts.size() == capacity) {
        return;
    }
    // Written once everything before it is done, so that the parts neither overlap nor leave
    // gaps, although the GPU works on several things at once.
    device_.vk().vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, frame.pool,
                                      static_cast<std::uint32_t>(frame.parts.size()));
    frame.parts.push_back(part);
}

void Profiler::read(std::size_t frame, FrameReport& report) const {
    const Frame& done = frames_.at(frame);
    report.draw_calls = done.draws;
    report.triangles = done.triangles;
    if (done.parts.empty()) {
        return;
    }
    std::array<std::uint64_t, capacity> ticks{};
    const VkResult result = device_.vk().vkGetQueryPoolResults(
        device_.handle(), done.pool, 0, static_cast<std::uint32_t>(done.parts.size()),
        sizeof(ticks), ticks.data(), sizeof(ticks[0]), VK_QUERY_RESULT_64_BIT);
    if (result != VK_SUCCESS) {
        return; // Not worth stopping for.
    }
    report.gpu_parts =
        part_times(std::span(ticks).first(done.parts.size()), done.parts, device_.gpu().clock);
}

} // namespace nf::ray::vulkan
