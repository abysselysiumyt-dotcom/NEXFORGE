// SPDX-License-Identifier: Apache-2.0
#include "vulkan/device.hpp"

#include "nexforge/core/log.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/gpu_selection.hpp"

#include <algorithm>
#include <cstring>

namespace nf::ray::vulkan {
namespace {

GpuType to_gpu_type(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return GpuType::Discrete;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return GpuType::Integrated;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return GpuType::Virtual;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return GpuType::Software;
    default:
        return GpuType::Other;
    }
}

std::uint64_t device_local_memory(const VolkInstanceTable& vk, VkPhysicalDevice device) {
    VkPhysicalDeviceMemoryProperties memory{};
    vk.vkGetPhysicalDeviceMemoryProperties(device, &memory);
    std::uint64_t largest = 0;
    for (std::uint32_t i = 0; i < memory.memoryHeapCount; ++i) {
        if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
            largest = std::max<std::uint64_t>(largest, memory.memoryHeaps[i].size);
        }
    }
    return largest;
}

std::uint32_t timestamp_bits(const VolkInstanceTable& vk, VkPhysicalDevice device,
                             std::uint32_t family) {
    std::uint32_t count = 0;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
    return families.at(family).timestampValidBits;
}

/// Finds a queue family that can draw and, when there is a surface, present.
Result<std::optional<std::uint32_t>>
find_queue_family(const VolkInstanceTable& vk, VkPhysicalDevice device, VkSurfaceKHR surface) {
    std::uint32_t count = 0;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
    for (std::uint32_t i = 0; i < count; ++i) {
        // Every GPU that can draw has a family that can do both.
        constexpr VkQueueFlags wanted = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        if ((families[i].queueFlags & wanted) != wanted) {
            continue;
        }
        VkBool32 can_present = VK_TRUE;
        if (surface != VK_NULL_HANDLE) {
            NF_RETURN_IF_ERROR(
                check(vk.vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &can_present),
                      "vkGetPhysicalDeviceSurfaceSupportKHR"));
        }
        if (can_present == VK_TRUE) {
            return std::optional(i);
        }
    }
    return std::optional<std::uint32_t>();
}

Result<bool> has_extension(const VolkInstanceTable& vk, VkPhysicalDevice device, const char* name) {
    auto extensions = enumerate<VkExtensionProperties>(
        "vkEnumerateDeviceExtensionProperties",
        [&](std::uint32_t* count, VkExtensionProperties* data) {
            return vk.vkEnumerateDeviceExtensionProperties(device, nullptr, count, data);
        });
    if (!extensions) {
        return extensions.error();
    }
    return std::ranges::any_of(extensions.value(), [name](const VkExtensionProperties& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

/// Fills in the queue family, or the reason this GPU cannot be used.
Status examine(const Instance& instance, VkSurfaceKHR surface, std::uint32_t api_version,
               PhysicalGpu& gpu) {
    const VolkInstanceTable& vk = instance.vk();
    std::string& reason = gpu.info.rejection_reason;

    if (api_version < minimum_api_version) {
        reason = std::format("supports Vulkan {}, but 1.3 is required (a driver update may add it)",
                             gpu.info.api_version);
        return {};
    }

    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &features13;
    vk.vkGetPhysicalDeviceFeatures2(gpu.handle, &features);
    if (features13.dynamicRendering == VK_FALSE || features13.synchronization2 == VK_FALSE) {
        reason = "lacks dynamic rendering or synchronization2";
        return {};
    }

    VkFormatProperties depth{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.handle, depth_format, &depth);
    if ((depth.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0) {
        reason = "lacks 32-bit depth buffers";
        return {};
    }

    const auto family = find_queue_family(vk, gpu.handle, surface);
    if (!family) {
        return family.error();
    }
    if (!family.value()) {
        reason = surface == VK_NULL_HANDLE ? "has no graphics queue"
                                           : "has no queue that can both draw and present here";
        return {};
    }
    gpu.queue_family = *family.value();
    gpu.clock.valid_bits = timestamp_bits(vk, gpu.handle, gpu.queue_family);

    if (surface != VK_NULL_HANDLE) {
        const auto swapchain = has_extension(vk, gpu.handle, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if (!swapchain) {
            return swapchain.error();
        }
        if (!swapchain.value()) {
            reason = "cannot present to a window";
        }
    }
    return {};
}

} // namespace

Result<std::vector<PhysicalGpu>> find_gpus(const Instance& instance, VkSurfaceKHR surface) {
    const VolkInstanceTable& vk = instance.vk();
    auto devices = enumerate<VkPhysicalDevice>(
        "vkEnumeratePhysicalDevices", [&](std::uint32_t* count, VkPhysicalDevice* data) {
            return vk.vkEnumeratePhysicalDevices(instance.handle(), count, data);
        });
    if (!devices) {
        return devices.error();
    }

    std::vector<PhysicalGpu> gpus;
    for (VkPhysicalDevice device : devices.value()) {
        VkPhysicalDeviceProperties properties{};
        vk.vkGetPhysicalDeviceProperties(device, &properties);
        const std::uint32_t version = properties.apiVersion;

        PhysicalGpu gpu;
        gpu.handle = device;
        gpu.info.index = static_cast<std::uint32_t>(gpus.size());
        gpu.info.name = properties.deviceName;
        gpu.info.type = to_gpu_type(properties.deviceType);
        gpu.info.api_version =
            std::format("{}.{}.{}", VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version),
                        VK_API_VERSION_PATCH(version));
        gpu.max_image_size = properties.limits.maxImageDimension2D;
        gpu.max_storage_buffer = properties.limits.maxStorageBufferRange;
        gpu.clock.nanoseconds_per_tick = properties.limits.timestampPeriod;
        gpu.info.device_memory_bytes = device_local_memory(vk, device);
        NF_RETURN_IF_ERROR(examine(instance, surface, version, gpu));
        gpus.push_back(std::move(gpu));
    }
    return gpus;
}

Result<std::unique_ptr<Device>> Device::create(const Instance& instance, VkSurfaceKHR surface,
                                               std::optional<std::uint32_t> gpu_index) {
    auto gpus = find_gpus(instance, surface);
    if (!gpus) {
        return gpus.error();
    }
    std::vector<GpuInfo> infos;
    for (const PhysicalGpu& gpu : gpus.value()) {
        infos.push_back(gpu.info);
    }
    const auto selected = select_gpu(infos, gpu_index);
    if (!selected) {
        return selected.error();
    }

    std::unique_ptr<Device> device(new Device(instance, std::move(gpus.value()[selected.value()])));
    const GpuInfo& info = device->gpu_.info;
    log::info("ray", "Using GPU {}: {} ({}, Vulkan {}, {} MiB)", info.index, info.name,
              to_string(info.type), info.api_version, info.device_memory_bytes / (1024 * 1024));
    if (info.type == GpuType::Software) {
        log::warning("ray", "This is a software renderer running on the CPU. Expect low speed.");
    }

    const float priority = 1.0F;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = device->gpu_.queue_family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;

    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;

    std::vector<const char*> extensions;
    if (surface != VK_NULL_HANDLE) {
        extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    VkPhysicalDeviceFeatures supported{};
    instance.vk().vkGetPhysicalDeviceFeatures(device->gpu_.handle, &supported);
    VkPhysicalDeviceFeatures wanted{};
    wanted.fillModeNonSolid = supported.fillModeNonSolid;
    device->wireframe_ = supported.fillModeNonSolid == VK_TRUE;
    VkDeviceCreateInfo create_info{};
    create_info.pEnabledFeatures = &wanted;
    create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    create_info.pNext = &features13;
    create_info.queueCreateInfoCount = 1;
    create_info.pQueueCreateInfos = &queue_info;
    create_info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    create_info.ppEnabledExtensionNames = extensions.data();

    const VolkInstanceTable& vk = instance.vk();
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDevice(device->gpu_.handle, &create_info, nullptr, &device->handle_),
              "vkCreateDevice"));

    // volk reads this one global to fill the table. Everything else goes through
    // the per-device table, so renderers do not share Vulkan function pointers.
    vkGetDeviceProcAddr = vk.vkGetDeviceProcAddr;
    volkLoadDeviceTable(&device->vk_, device->handle_);
    device->vk_.vkGetDeviceQueue(device->handle_, device->gpu_.queue_family, 0, &device->queue_);

    const auto allocator = create_allocator(*device);
    if (!allocator) {
        return allocator.error();
    }
    device->allocator_ = allocator.value();
    return device;
}

Device::~Device() {
    if (allocator_ != nullptr) {
        destroy_allocator(allocator_);
    }
    if (handle_ != VK_NULL_HANDLE) {
        vk_.vkDestroyDevice(handle_, nullptr);
    }
}

Status Device::wait_idle() const {
    return check(vk_.vkDeviceWaitIdle(handle_), "vkDeviceWaitIdle");
}

} // namespace nf::ray::vulkan
