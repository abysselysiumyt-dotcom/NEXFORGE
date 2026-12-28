// SPDX-License-Identifier: Apache-2.0
#include "vulkan/gpu_selection.hpp"

#include <tuple>

namespace nf::ray {

std::string_view to_string(GpuType type) {
    switch (type) {
    case GpuType::Discrete:
        return "discrete";
    case GpuType::Integrated:
        return "integrated";
    case GpuType::Virtual:
        return "virtual";
    case GpuType::Software:
        return "software";
    case GpuType::Other:
        return "other";
    }
    return "other";
}

namespace vulkan {
namespace {

int type_rank(GpuType type) {
    switch (type) {
    case GpuType::Discrete:
        return 4;
    case GpuType::Integrated:
        return 3;
    case GpuType::Virtual:
        return 2;
    case GpuType::Other:
        return 1;
    case GpuType::Software:
        return 0;
    }
    return 0;
}

} // namespace

Result<std::size_t> select_gpu(std::span<const GpuInfo> gpus,
                               std::optional<std::uint32_t> requested_index) {
    if (gpus.empty()) {
        return make_error(ErrorCode::Unsupported,
                          "No Vulkan GPU was found. Install or update your graphics driver.");
    }

    if (requested_index) {
        if (*requested_index >= gpus.size()) {
            return make_error(ErrorCode::NotFound, "GPU {} does not exist; this machine has {}",
                              *requested_index, gpus.size());
        }
        const GpuInfo& gpu = gpus[*requested_index];
        if (!gpu.rejection_reason.empty()) {
            return make_error(ErrorCode::Unsupported, "GPU {} ({}) cannot be used: {}",
                              *requested_index, gpu.name, gpu.rejection_reason);
        }
        return static_cast<std::size_t>(*requested_index);
    }

    std::optional<std::size_t> best;
    const auto rank = [&gpus](std::size_t i) {
        return std::tuple(type_rank(gpus[i].type), gpus[i].device_memory_bytes);
    };
    for (std::size_t i = 0; i < gpus.size(); ++i) {
        if (gpus[i].rejection_reason.empty() && (!best || rank(i) > rank(*best))) {
            best = i;
        }
    }
    if (best) {
        return *best;
    }

    std::string reasons;
    for (const GpuInfo& gpu : gpus) {
        reasons += std::format("\n  - {}: {}", gpu.name, gpu.rejection_reason);
    }
    return make_error(ErrorCode::Unsupported, "No GPU in this machine can run NEXFORGE:{}",
                      std::string_view(reasons));
}

} // namespace vulkan
} // namespace nf::ray
