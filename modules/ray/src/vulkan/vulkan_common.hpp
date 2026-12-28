// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <volk.h>

#include <cstdint>
#include <string_view>
#include <vector>

namespace nf::ray::vulkan {

/// The oldest Vulkan version NEXFORGE runs on. See ADR-0005.
inline constexpr std::uint32_t minimum_api_version = VK_API_VERSION_1_3;

[[nodiscard]] std::string_view result_name(VkResult result);

/// Turns a VkResult into a Status. Any code other than VK_SUCCESS is an error.
[[nodiscard]] Status check(VkResult result, std::string_view call,
                           std::source_location where = std::source_location::current());

/// Calls a Vulkan "enumerate" function twice: for the count, then the data.
template <typename T, typename Function>
[[nodiscard]] Result<std::vector<T>> enumerate(std::string_view call, Function &&function,
                                               T prototype = T{}) {
    std::vector<T> items;
    VkResult result = VK_INCOMPLETE;
    while (result == VK_INCOMPLETE) {
        std::uint32_t count = 0;
        NF_RETURN_IF_ERROR(check(function(&count, static_cast<T *>(nullptr)), call));
        items.assign(count, prototype);
        if (count == 0) {
            return items;
        }
        result = function(&count, items.data());
        items.resize(count, prototype);
    }
    NF_RETURN_IF_ERROR(check(result, call));
    return items;
}

} // namespace nf::ray::vulkan
