// SPDX-License-Identifier: Apache-2.0
#include "vulkan/vulkan_common.hpp"

namespace nf::ray::vulkan {

std::string_view result_name(VkResult result) {
#define NF_CASE(name)                                                                              \
    case name:                                                                                     \
        return #name
    switch (result) {
        NF_CASE(VK_SUCCESS);
        NF_CASE(VK_NOT_READY);
        NF_CASE(VK_TIMEOUT);
        NF_CASE(VK_INCOMPLETE);
        NF_CASE(VK_ERROR_OUT_OF_HOST_MEMORY);
        NF_CASE(VK_ERROR_OUT_OF_DEVICE_MEMORY);
        NF_CASE(VK_ERROR_INITIALIZATION_FAILED);
        NF_CASE(VK_ERROR_DEVICE_LOST);
        NF_CASE(VK_ERROR_MEMORY_MAP_FAILED);
        NF_CASE(VK_ERROR_LAYER_NOT_PRESENT);
        NF_CASE(VK_ERROR_EXTENSION_NOT_PRESENT);
        NF_CASE(VK_ERROR_FEATURE_NOT_PRESENT);
        NF_CASE(VK_ERROR_INCOMPATIBLE_DRIVER);
        NF_CASE(VK_ERROR_TOO_MANY_OBJECTS);
        NF_CASE(VK_ERROR_FORMAT_NOT_SUPPORTED);
        NF_CASE(VK_ERROR_SURFACE_LOST_KHR);
        NF_CASE(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR);
        NF_CASE(VK_SUBOPTIMAL_KHR);
        NF_CASE(VK_ERROR_OUT_OF_DATE_KHR);
    default:
        return "unlisted VkResult";
    }
#undef NF_CASE
}

Status check(VkResult result, std::string_view call, std::source_location where) {
    if (result == VK_SUCCESS) {
        return {};
    }
    return Error{
        ErrorCode::Graphics,
        std::format("{} failed: {} ({})", call, result_name(result), static_cast<int>(result)),
        where};
}

} // namespace nf::ray::vulkan
