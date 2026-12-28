// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/ray/renderer.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace nf::ray::vulkan {

/// Picks a GPU: discrete before integrated before virtual before software, then
/// the one with the most memory. Unsuitable GPUs are never picked, not even when
/// asked for by index. This is a pure function, so tests need no GPU.
[[nodiscard]] Result<std::size_t> select_gpu(std::span<const GpuInfo> gpus,
                                             std::optional<std::uint32_t> requested_index);

} // namespace nf::ray::vulkan
