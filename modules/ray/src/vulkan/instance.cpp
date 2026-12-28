// SPDX-License-Identifier: Apache-2.0
#include "vulkan/instance.hpp"

#include "nexforge/core/log.hpp"

#include <algorithm>
#include <cstring>

namespace nf::ray::vulkan {
namespace {

constexpr const char *validation_layer = "VK_LAYER_KHRONOS_validation";

Result<bool> has_validation_layer() {
    auto layers = enumerate<VkLayerProperties>(
        "vkEnumerateInstanceLayerProperties", [](std::uint32_t *count, VkLayerProperties *data) {
            return vkEnumerateInstanceLayerProperties(count, data);
        });
    if (!layers) {
        return layers.error();
    }
    return std::ranges::any_of(layers.value(), [](const VkLayerProperties &layer) {
        return std::strcmp(layer.layerName, validation_layer) == 0;
    });
}

Result<bool> validation_layer_has_extension(const char *name) {
    auto extensions = enumerate<VkExtensionProperties>(
        "vkEnumerateInstanceExtensionProperties",
        [](std::uint32_t *count, VkExtensionProperties *data) {
            return vkEnumerateInstanceExtensionProperties(validation_layer, count, data);
        });
    if (!extensions) {
        return extensions.error();
    }
    return std::ranges::any_of(extensions.value(), [name](const VkExtensionProperties &extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

} // namespace

VkBool32 Instance::on_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                              VkDebugUtilsMessageTypeFlagsEXT types,
                              const VkDebugUtilsMessengerCallbackDataEXT *data, void *user_data) {
    auto &instance = *static_cast<Instance *>(user_data);
    const bool from_validation = (types & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) != 0;
    LogLevel level = LogLevel::Debug;
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        level = LogLevel::Error;
    } else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        level = LogLevel::Warning;
    }
    if (from_validation && level == LogLevel::Error) {
        ++instance.errors_;
    } else if (from_validation && level == LogLevel::Warning) {
        ++instance.warnings_;
    }
    log::message(level, from_validation ? "vulkan-validation" : "vulkan", "{}",
                 std::string_view(data->pMessage));
    return VK_FALSE;
}

Result<std::unique_ptr<Instance>> Instance::create(const InstanceDesc &desc) {
    if (volkInitialize() != VK_SUCCESS) {
        return make_error(ErrorCode::Unsupported,
                          "Vulkan is not installed. Install or update your graphics driver.");
    }
    const std::uint32_t loader_version = volkGetInstanceVersion();
    if (loader_version < minimum_api_version) {
        return make_error(
            ErrorCode::Unsupported,
            "NEXFORGE needs Vulkan {}.{} but this system's Vulkan loader is {}.{}. "
            "Update your graphics driver.",
            VK_API_VERSION_MAJOR(minimum_api_version), VK_API_VERSION_MINOR(minimum_api_version),
            VK_API_VERSION_MAJOR(loader_version), VK_API_VERSION_MINOR(loader_version));
    }

    bool use_validation = false;
    if (desc.validation != Validation::Off) {
        const auto available = has_validation_layer();
        if (!available) {
            return available.error();
        }
        use_validation = available.value();
        if (!use_validation && desc.validation == Validation::Required) {
            return make_error(ErrorCode::Unsupported,
                              "The Vulkan validation layer is required but not installed. It is "
                              "part of the Vulkan SDK.");
        }
        if (!use_validation) {
            log::warning("ray", "The Vulkan validation layer is not installed, so incorrect API "
                                "use will not be reported. It is part of the Vulkan SDK.");
        }
    }

    // The object exists before the VkInstance so that messages about instance
    // creation can already be counted.
    std::unique_ptr<Instance> instance(new Instance());

    std::vector<const char *> extensions;
    for (const std::string &extension : desc.extensions) {
        extensions.push_back(extension.c_str());
    }

    const VkApplicationInfo application{
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pNext = nullptr,
        .pApplicationName = desc.application_name.c_str(),
        .applicationVersion = 0,
        .pEngineName = "NEXFORGE",
        .engineVersion = VK_MAKE_API_VERSION(0, 0, 1, 0),
        .apiVersion = minimum_api_version,
    };
    VkInstanceCreateInfo create_info{};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create_info.pApplicationInfo = &application;

    VkDebugUtilsMessengerCreateInfoEXT messenger_info{};
    messenger_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    messenger_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                                     VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                     VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
    messenger_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                 VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                 VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    messenger_info.pfnUserCallback = &Instance::on_message;
    messenger_info.pUserData = instance.get();

    // Reports missing or wrong barriers, which otherwise show up only as rare
    // corruption on some GPUs.
    const VkValidationFeatureEnableEXT enabled_checks[] = {
        VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT validation_features{};
    validation_features.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    validation_features.enabledValidationFeatureCount = 1;
    validation_features.pEnabledValidationFeatures = enabled_checks;

    if (use_validation) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        create_info.enabledLayerCount = 1;
        create_info.ppEnabledLayerNames = &validation_layer;
        create_info.pNext = &messenger_info;

        const auto extra_checks =
            validation_layer_has_extension(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        if (!extra_checks) {
            return extra_checks.error();
        }
        if (extra_checks.value()) {
            extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
            messenger_info.pNext = &validation_features;
        } else {
            log::warning("ray", "This validation layer cannot check synchronisation");
        }
    }
    create_info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    create_info.ppEnabledExtensionNames = extensions.data();

    NF_RETURN_IF_ERROR(
        check(vkCreateInstance(&create_info, nullptr, &instance->handle_), "vkCreateInstance"));
    volkLoadInstanceTable(&instance->vk_, instance->handle_);

    if (use_validation) {
        messenger_info.pNext = nullptr;
        NF_RETURN_IF_ERROR(
            check(instance->vk_.vkCreateDebugUtilsMessengerEXT(instance->handle_, &messenger_info,
                                                               nullptr, &instance->messenger_),
                  "vkCreateDebugUtilsMessengerEXT"));
    }
    return instance;
}

Instance::~Instance() {
    if (messenger_ != VK_NULL_HANDLE) {
        vk_.vkDestroyDebugUtilsMessengerEXT(handle_, messenger_, nullptr);
    }
    if (handle_ != VK_NULL_HANDLE) {
        vk_.vkDestroyInstance(handle_, nullptr);
    }
}

} // namespace nf::ray::vulkan
