// SPDX-License-Identifier: Apache-2.0
#include "vulkan/profiler.hpp"

#include <doctest/doctest.h>

using namespace nf;
using namespace nf::ray;
using namespace nf::ray::vulkan;
using doctest::Approx;

namespace {

float time_of(const std::array<float, gpu_part_count>& times, GpuPart part) {
    return times.at(static_cast<std::size_t>(part));
}

} // namespace

TEST_CASE("Times of the GPU are given to the part that ended with them") {
    const std::vector<std::uint64_t> ticks{1000, 3000, 4000, 9000, 9500};
    const std::vector<std::optional<GpuPart>> parts{std::nullopt, GpuPart::Objects, std::nullopt,
                                                    GpuPart::Clouds, GpuPart::Objects};
    const auto times = part_times(ticks, parts, {500.0F, 64});
    CHECK(time_of(times, GpuPart::Objects) == Approx(1.25F)); // 2500 ticks of half a microsecond.
    CHECK(time_of(times, GpuPart::Clouds) == Approx(2.5F));
    CHECK(time_of(times, GpuPart::Sky) == 0.0F);
    CHECK(time_of(part_times({}, {}, {}), GpuPart::Sky) == 0.0F);
}

TEST_CASE("A clock that starts anew between two times does no harm") {
    const std::vector<std::uint64_t> ticks{(1ULL << 36U) - 1000, 1000};
    const std::vector<std::optional<GpuPart>> parts{std::nullopt, GpuPart::Sky};
    CHECK(time_of(part_times(ticks, parts, {1000.0F, 36}), GpuPart::Sky) == Approx(2.0F));
}
