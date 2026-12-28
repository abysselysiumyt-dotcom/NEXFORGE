// SPDX-License-Identifier: Apache-2.0
#include "vulkan/gpu_selection.hpp"

#include <doctest/doctest.h>

using nf::ray::GpuInfo;
using nf::ray::GpuType;
using nf::ray::vulkan::select_gpu;

namespace {

GpuInfo gpu(const char* name, GpuType type, std::uint64_t memory, const char* rejection = "") {
    GpuInfo info;
    info.name = name;
    info.type = type;
    info.device_memory_bytes = memory;
    info.rejection_reason = rejection;
    return info;
}

} // namespace

TEST_CASE("A discrete GPU wins even with less memory") {
    const std::vector gpus{gpu("cpu", GpuType::Software, 64), gpu("igpu", GpuType::Integrated, 32),
                           gpu("dgpu", GpuType::Discrete, 8)};
    const auto selected = select_gpu(gpus, std::nullopt);
    REQUIRE(selected.ok());
    CHECK(selected.value() == 2);
}

TEST_CASE("Between equal types the one with more memory wins, then the first") {
    const std::vector gpus{gpu("small", GpuType::Discrete, 4), gpu("big", GpuType::Discrete, 8),
                           gpu("also big", GpuType::Discrete, 8)};
    CHECK(select_gpu(gpus, std::nullopt).value() == 1);
}

TEST_CASE("Unsuitable GPUs are passed over") {
    const std::vector gpus{gpu("old", GpuType::Discrete, 8, "supports Vulkan 1.1"),
                           gpu("igpu", GpuType::Integrated, 2)};
    CHECK(select_gpu(gpus, std::nullopt).value() == 1);
}

TEST_CASE("Software rendering is the last resort but still allowed") {
    const std::vector gpus{gpu("cpu", GpuType::Software, 8)};
    CHECK(select_gpu(gpus, std::nullopt).value() == 0);
}

TEST_CASE("When nothing is suitable the error says why for each GPU") {
    const std::vector gpus{gpu("old", GpuType::Discrete, 8, "supports Vulkan 1.1"),
                           gpu("odd", GpuType::Other, 8, "has no graphics queue")};
    const auto selected = select_gpu(gpus, std::nullopt);
    REQUIRE_FALSE(selected.ok());
    CHECK(selected.error().message.find("old: supports Vulkan 1.1") != std::string::npos);
    CHECK(selected.error().message.find("odd: has no graphics queue") != std::string::npos);
}

TEST_CASE("No GPUs at all is an error") { CHECK_FALSE(select_gpu({}, std::nullopt).ok()); }

TEST_CASE("A requested GPU is used if it can be") {
    const std::vector gpus{gpu("dgpu", GpuType::Discrete, 8), gpu("igpu", GpuType::Integrated, 2),
                           gpu("old", GpuType::Discrete, 8, "supports Vulkan 1.1")};
    CHECK(select_gpu(gpus, 1).value() == 1);
    CHECK(select_gpu(gpus, 2).error().code == nf::ErrorCode::Unsupported);
    CHECK(select_gpu(gpus, 3).error().code == nf::ErrorCode::NotFound);
}
