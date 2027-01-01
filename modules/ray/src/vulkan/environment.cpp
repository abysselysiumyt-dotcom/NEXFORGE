// SPDX-License-Identifier: Apache-2.0
#include "vulkan/environment.hpp"

#include "shaders/atmosphere_frag.hpp"
#include "shaders/cloud_noise_comp.hpp"
#include "shaders/clouds_frag.hpp"
#include "shaders/fullscreen_vert.hpp"
#include "shaders/material_shadow_vert.hpp"
#include "shaders/shadow_frag.hpp"
#include "shaders/shadow_vert.hpp"
#include "shaders/sky_frag.hpp"
#include "vulkan/image_use.hpp"
#include "vulkan/shader_module.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>

namespace nf::ray::vulkan {
namespace {

constexpr VkFormat light_format = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat noise_format = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkShaderStageFlags constant_stages =
    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

struct Constants {
    std::uint32_t view;
    std::uint32_t cascade;
};

constexpr VkPipelineStageFlags2 depth_stages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr ImageUse drawing_depth{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, depth_stages,
                                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT};
/// The old contents are not needed, but earlier pictures must have finished reading them.
constexpr ImageUse sampled_before{VK_IMAGE_LAYOUT_UNDEFINED,
                                  VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE};

void set_area(const VolkDeviceTable& vk, VkCommandBuffer commands, VkOffset2D corner,
              VkExtent2D size) {
    const VkViewport viewport{static_cast<float>(corner.x),
                              static_cast<float>(corner.y),
                              static_cast<float>(size.width),
                              static_cast<float>(size.height),
                              0.0F,
                              1.0F};
    const VkRect2D scissor{corner, size};
    vk.vkCmdSetViewport(commands, 0, 1, &viewport);
    vk.vkCmdSetScissor(commands, 0, 1, &scissor);
}

/// The parts of a pipeline that are the same for all of these.
struct PipelineParts {
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    VkPipelineInputAssemblyStateCreateInfo input_assembly{};
    VkPipelineViewportStateCreateInfo viewport{};
    VkPipelineRasterizationStateCreateInfo rasterization{};
    VkPipelineMultisampleStateCreateInfo multisample{};
    VkPipelineDepthStencilStateCreateInfo depth{};
    VkPipelineColorBlendAttachmentState attachment{};
    VkPipelineColorBlendStateCreateInfo blend{};
    std::array<VkDynamicState, 2> dynamic_states{VK_DYNAMIC_STATE_VIEWPORT,
                                                 VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    VkPipelineRenderingCreateInfo rendering{};
    VkGraphicsPipelineCreateInfo info{};

    PipelineParts() {
        vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterization.polygonMode = VK_POLYGON_MODE_FILL;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        rasterization.lineWidth = 1.0F;
        multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.pAttachments = &attachment;
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
        dynamic.pDynamicStates = dynamic_states.data();
        rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.pNext = &rendering;
        info.pVertexInputState = &vertex_input;
        info.pInputAssemblyState = &input_assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &rasterization;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
    }
    PipelineParts(const PipelineParts&) = delete;
    PipelineParts& operator=(const PipelineParts&) = delete;
    ~PipelineParts() = default;

    [[nodiscard]] Result<VkPipeline> create(const Device& device) const {
        VkPipeline pipeline = VK_NULL_HANDLE;
        NF_RETURN_IF_ERROR(check(device.vk().vkCreateGraphicsPipelines(
                                     device.handle(), VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
                                 "vkCreateGraphicsPipelines"));
        return pipeline;
    }
};

/// Whether the sky of both looks the same, so that it need not be painted again.
bool same_sky(const ViewData& a, const ViewData& b) {
    // The shader uses no height below 50 m, and above that the colours change over kilometres.
    // Exact heights would never be the same: even a camera that only turns seems to move a
    // little, since its place is calculated from its matrix.
    const float height = std::max(a.eye.y * a.eye.w, 50.0F);
    const float other = std::max(b.eye.y * b.eye.w, 50.0F);
    return std::abs(height - other) <= (height - 50.0F) * 0.01F &&
           a.sun_direction == b.sun_direction && a.sun_light == b.sun_light &&
           a.moon_direction == b.moon_direction && a.moon_light == b.moon_light &&
           a.fog.z == b.fog.z;
}

bool same_clouds(const ViewData& a, const ViewData& b) {
    return a.eye == b.eye && a.rays == b.rays && a.clouds == b.clouds &&
           a.cloud_picture == b.cloud_picture;
}

VkExtent2D level_size(VkExtent2D extent, std::uint32_t level) {
    return {std::max(extent.width >> level, 1U), std::max(extent.height >> level, 1U)};
}

} // namespace

Result<std::unique_ptr<Environment>> Environment::create(const Device& device,
                                                         const Uploader& uploader,
                                                         const SceneBuffers& scene,
                                                         const MaterialStore& materials) {
    std::unique_ptr<Environment> result(new Environment(device, uploader));
    result->slow_ = device.gpu().info.type == GpuType::Software;
    NF_RETURN_IF_ERROR(result->create_layouts(scene, materials));
    NF_RETURN_IF_ERROR(result->create_samplers());
    NF_RETURN_IF_ERROR(result->create_images({1, 1}, 1, 1, {1, 1}, {1, 1}, {1, 1}));
    return result;
}

Status Environment::create_layouts(const SceneBuffers& scene, const MaterialStore& materials) {
    const VolkDeviceTable& vk = device_.vk();
    std::array<VkDescriptorSetLayoutBinding, 6> bindings{};
    for (std::uint32_t i = 0; i < bindings.size(); ++i) {
        bindings.at(i).binding = i;
        bindings.at(i).descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings.at(i).descriptorCount = 1;
        bindings.at(i).stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    set_info.pBindings = bindings.data();
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorSetLayout(device_.handle(), &set_info, nullptr, &set_layout_),
              "vkCreateDescriptorSetLayout"));
    const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                         static_cast<std::uint32_t>(bindings.size())};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device_.handle(), &pool_info, nullptr, &pool_),
              "vkCreateDescriptorPool"));
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &set_layout_;
    NF_RETURN_IF_ERROR(check(vk.vkAllocateDescriptorSets(device_.handle(), &allocate, &set_),
                             "vkAllocateDescriptorSets"));

    const VkPushConstantRange constants{constant_stages, 0, sizeof(Constants)};
    const auto create = [&](VkDescriptorSetLayout second, VkPipelineLayout& out) {
        const std::array sets{scene.descriptor_layout(), second};
        VkPipelineLayoutCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = static_cast<std::uint32_t>(sets.size());
        info.pSetLayouts = sets.data();
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &constants;
        return check(vk.vkCreatePipelineLayout(device_.handle(), &info, nullptr, &out),
                     "vkCreatePipelineLayout");
    };
    NF_RETURN_IF_ERROR(create(set_layout_, layout_));
    return create(materials.descriptor_layout(), shadow_layout_);
}

Status Environment::create_samplers() {
    const VolkDeviceTable& vk = device_.vk();
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.maxLod = VK_LOD_CLAMP_NONE;
    // Around the horizon there is no edge. Above and below there is.
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    NF_RETURN_IF_ERROR(check(vk.vkCreateSampler(device_.handle(), &info, nullptr, &sky_sampler_),
                             "vkCreateSampler"));
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    NF_RETURN_IF_ERROR(check(vk.vkCreateSampler(device_.handle(), &info, nullptr, &clamp_sampler_),
                             "vkCreateSampler"));
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    NF_RETURN_IF_ERROR(check(vk.vkCreateSampler(device_.handle(), &info, nullptr, &repeat_sampler_),
                             "vkCreateSampler"));
    // Compares depths instead of returning them. Not all GPUs can also blend the results.
    VkFormatProperties properties{};
    device_.instance().vk().vkGetPhysicalDeviceFormatProperties(device_.gpu().handle, depth_format,
                                                                &properties);
    const bool smooth =
        (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    info.magFilter = smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = info.magFilter;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.magFilter = VK_FILTER_NEAREST;
    info.minFilter = VK_FILTER_NEAREST;
    NF_RETURN_IF_ERROR(check(vk.vkCreateSampler(device_.handle(), &info, nullptr, &exact_sampler_),
                             "vkCreateSampler"));
    info.magFilter = smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = info.magFilter;
    info.compareEnable = VK_TRUE;
    info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    return check(vk.vkCreateSampler(device_.handle(), &info, nullptr, &shadow_sampler_),
                 "vkCreateSampler");
}

Status Environment::create_images(VkExtent2D sky, std::uint32_t noise, std::uint32_t shadow,
                                  VkExtent2D clouds, VkExtent2D behind, VkExtent2D depth) {
    const VolkDeviceTable& vk = device_.vk();
    constexpr VkImageUsageFlags drawn_and_read =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    // Zero means that the present one is fine.
    std::vector<std::pair<VkImage, VkImageAspectFlags>> fresh;
    if (sky.width > 0) {
        const auto levels =
            static_cast<std::uint32_t>(std::bit_width(std::max(sky.width, sky.height)));
        auto image = GpuImage::create(device_, sky, light_format,
                                      drawn_and_read | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                          VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                      VK_IMAGE_ASPECT_COLOR_BIT, levels);
        if (!image) {
            return image.error();
        }
        const auto target = create_image_view(device_, image.value().handle(), light_format,
                                              VK_IMAGE_ASPECT_COLOR_BIT);
        if (!target) {
            return target.error();
        }
        vk.vkDestroyImageView(device_.handle(), sky_target_, nullptr);
        sky_target_ = target.value();
        sky_.reset();
        sky_.emplace(std::move(image).value());
        sky_levels_ = levels;
        fresh.emplace_back(sky_->handle(), VK_IMAGE_ASPECT_COLOR_BIT);
    }
    if (noise > 0) {
        auto image = GpuImage::create_volume(
            device_, noise, noise_format, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        if (!image) {
            return image.error();
        }
        noise_.reset();
        noise_.emplace(std::move(image).value());
        fresh.emplace_back(noise_->handle(), VK_IMAGE_ASPECT_COLOR_BIT);
    }
    if (shadow > 0) {
        auto image = GpuImage::create(device_, {shadow, shadow}, depth_format,
                                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                          VK_IMAGE_USAGE_SAMPLED_BIT,
                                      VK_IMAGE_ASPECT_DEPTH_BIT);
        if (!image) {
            return image.error();
        }
        shadow_.reset();
        shadow_.emplace(std::move(image).value());
        shadow_size_ = shadow;
        fresh.emplace_back(shadow_->handle(), VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    if (clouds.width > 0) {
        auto image = GpuImage::create(device_, clouds, light_format,
                                      drawn_and_read | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                      VK_IMAGE_ASPECT_COLOR_BIT);
        if (!image) {
            return image.error();
        }
        clouds_.reset();
        clouds_.emplace(std::move(image).value());
        fresh.emplace_back(clouds_->handle(), VK_IMAGE_ASPECT_COLOR_BIT);
    }
    if (behind.width > 0) {
        behind_levels_ = std::min(
            static_cast<std::uint32_t>(std::bit_width(std::min(behind.width, behind.height))), 7U);
        auto image = GpuImage::create(device_, behind, texture_format,
                                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                          VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                      VK_IMAGE_ASPECT_COLOR_BIT, behind_levels_);
        if (!image) {
            return image.error();
        }
        behind_.reset();
        behind_.emplace(std::move(image).value());
        fresh.emplace_back(behind_->handle(), VK_IMAGE_ASPECT_COLOR_BIT);
    }
    if (depth.width > 0) {
        auto image =
            GpuImage::create(device_, depth, depth_format,
                             VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                 VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                             VK_IMAGE_ASPECT_DEPTH_BIT);
        if (!image) {
            return image.error();
        }
        behind_depth_.reset();
        behind_depth_.emplace(std::move(image).value());
        fresh.emplace_back(behind_depth_->handle(), VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    forget();
    write_descriptors();
    // Shaders may look at them before anything was painted.
    return uploader_.run([&](VkCommandBuffer commands) {
        for (const auto& [image, aspect] : fresh) {
            if (clouds.width > 0 && image == clouds_->handle()) {
                // New memory can hold numbers that are not even valid.
                transition(vk, commands, image, use::nothing, use::transfer_target);
                const VkClearColorValue clear{{0.0F, 0.0F, 0.0F, 1.0F}};
                const VkImageSubresourceRange range{aspect, 0, 1, 0, 1};
                vk.vkCmdClearColorImage(commands, image, use::transfer_target.layout, &clear, 1,
                                        &range);
                transition(vk, commands, image, use::transfer_target, use::sampling);
                continue;
            }
            transition(vk, commands, image, use::nothing, use::sampling, aspect);
        }
    });
}

void Environment::write_descriptors() const {
    const std::array<VkDescriptorImageInfo, 6> images{{
        {sky_sampler_, sky_->view(), use::sampling.layout},
        {repeat_sampler_, noise_->view(), use::sampling.layout},
        {shadow_sampler_, shadow_->view(), use::sampling.layout},
        {sky_sampler_, clouds_->view(), use::sampling.layout},
        {clamp_sampler_, behind_->view(), use::sampling.layout},
        {exact_sampler_, behind_depth_->view(), use::sampling.layout},
    }};
    std::array<VkWriteDescriptorSet, 6> writes{};
    for (std::uint32_t i = 0; i < writes.size(); ++i) {
        writes.at(i).sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes.at(i).dstSet = set_;
        writes.at(i).dstBinding = i;
        writes.at(i).descriptorCount = 1;
        writes.at(i).descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes.at(i).pImageInfo = &images.at(i);
    }
    device_.vk().vkUpdateDescriptorSets(device_.handle(), static_cast<std::uint32_t>(writes.size()),
                                        writes.data(), 0, nullptr);
}

Environment::~Environment() {
    const VolkDeviceTable& vk = device_.vk();
    for (const Background& background : backgrounds_) {
        vk.vkDestroyPipeline(device_.handle(), background.pipeline, nullptr);
    }
    for (const VkPipeline pipeline :
         {sky_pipeline_, cloud_pipeline_, shadow_pipeline_, cutout_pipeline_}) {
        vk.vkDestroyPipeline(device_.handle(), pipeline, nullptr);
    }
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), shadow_layout_, nullptr);
    for (const VkSampler sampler :
         {sky_sampler_, repeat_sampler_, clamp_sampler_, shadow_sampler_, exact_sampler_}) {
        vk.vkDestroySampler(device_.handle(), sampler, nullptr);
    }
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), set_layout_, nullptr);
    vk.vkDestroyImageView(device_.handle(), sky_target_, nullptr);
}

VkExtent2D Environment::cloud_size(VkExtent2D picture, float detail) const {
    // Large screens get larger pixels instead of more of them.
    const float most = slow_ ? 640.0F * 360.0F : 1920.0F * 1080.0F;
    const float width = static_cast<float>(picture.width);
    const float height = static_cast<float>(picture.height);
    const float wanted = std::clamp(slow_ ? detail * 0.5F : detail, 0.05F, 1.0F);
    const float scale = std::min(wanted, std::sqrt(most / (width * height)));
    return {std::max(static_cast<std::uint32_t>(width * scale), 1U),
            std::max(static_cast<std::uint32_t>(height * scale), 1U)};
}

Vec2 Environment::cloud_part(VkExtent2D size) const {
    const VkExtent2D whole = clouds_->extent();
    return {static_cast<float>(size.width) / static_cast<float>(whole.width),
            static_cast<float>(size.height) / static_cast<float>(whole.height)};
}

Status Environment::prepare(const Needs& needs) {
    VkExtent2D sky{};
    VkExtent2D clouds{};
    VkExtent2D behind{};
    std::uint32_t noise = 0;
    std::uint32_t shadow = 0;
    if (needs.sky && sky_pipeline_ == VK_NULL_HANDLE) {
        auto pipeline = fullscreen_pipeline(atmosphere_frag, light_format, false);
        if (!pipeline) {
            return pipeline.error();
        }
        sky_pipeline_ = pipeline.value();
    }
    if (needs.sky && sky_->extent().width == 1) {
        sky = {256, 128}; // The shaders count on this size when they choose a level.
    }
    const bool cloudy = needs.clouds.width > 0;
    if (cloudy && cloud_pipeline_ == VK_NULL_HANDLE) {
        auto pipeline = fullscreen_pipeline(clouds_frag, light_format, false);
        if (!pipeline) {
            return pipeline.error();
        }
        cloud_pipeline_ = pipeline.value();
    }
    if ((cloudy || needs.water) && noise_->extent().width == 1) {
        noise = slow_ ? 64 : 128;
    }
    // In steps, so that enlarging a window does not make a new one every frame.
    const auto enlarged = [](VkExtent2D size, VkExtent2D present) -> VkExtent2D {
        if (size.width <= present.width && size.height <= present.height) {
            return {};
        }
        const auto step = [](std::uint32_t a, std::uint32_t b) {
            return (std::max(a, b) + 63U) / 64U * 64U;
        };
        return {step(size.width, present.width), step(size.height, present.height)};
    };
    if (cloudy) {
        clouds = enlarged(needs.clouds, clouds_->extent());
    }
    if (needs.behind.width > 0) {
        behind = enlarged(needs.behind, behind_->extent());
    }
    VkExtent2D depth{};
    if (needs.water) {
        depth = enlarged(needs.behind, behind_depth_->extent());
    }
    if (needs.shadows && shadow_pipeline_ == VK_NULL_HANDLE) {
        NF_RETURN_IF_ERROR(create_shadow_pipelines());
    }
    if (needs.shadows && shadow_size_ == 1) {
        shadow = slow_ ? 2048 : 4096;
    }
    if (sky.width == 0 && clouds.width == 0 && noise == 0 && shadow == 0 && behind.width == 0 &&
        depth.width == 0) {
        return {};
    }
    NF_RETURN_IF_ERROR(device_.wait_idle());
    NF_RETURN_IF_ERROR(create_images(sky, noise, shadow, clouds, behind, depth));
    return noise > 0 ? paint_noise() : Status();
}

Status Environment::paint_noise() {
    // Only happens once, so everything it needs goes away again.
    const VolkDeviceTable& vk = device_.vk();
    struct Temporary {
        const Device& device;
        VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        explicit Temporary(const Device& d) : device(d) {}
        Temporary(const Temporary&) = delete;
        Temporary& operator=(const Temporary&) = delete;
        ~Temporary() {
            device.vk().vkDestroyPipeline(device.handle(), pipeline, nullptr);
            device.vk().vkDestroyPipelineLayout(device.handle(), layout, nullptr);
            device.vk().vkDestroyDescriptorPool(device.handle(), pool, nullptr);
            device.vk().vkDestroyDescriptorSetLayout(device.handle(), set_layout, nullptr);
        }
    } temporary(device_);

    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 1;
    set_info.pBindings = &binding;
    NF_RETURN_IF_ERROR(check(
        vk.vkCreateDescriptorSetLayout(device_.handle(), &set_info, nullptr, &temporary.set_layout),
        "vkCreateDescriptorSetLayout"));
    const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device_.handle(), &pool_info, nullptr, &temporary.pool),
              "vkCreateDescriptorPool"));
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = temporary.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &temporary.set_layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(check(vk.vkAllocateDescriptorSets(device_.handle(), &allocate, &set),
                             "vkAllocateDescriptorSets"));
    const VkDescriptorImageInfo image{VK_NULL_HANDLE, noise_->view(), VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    write.pImageInfo = &image;
    vk.vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &temporary.set_layout;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreatePipelineLayout(device_.handle(), &layout_info, nullptr, &temporary.layout),
              "vkCreatePipelineLayout"));
    ShaderModule shader(device_);
    NF_RETURN_IF_ERROR(shader.load(cloud_noise_comp));
    VkComputePipelineCreateInfo pipeline_info{};
    pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    pipeline_info.stage = shader.stage(VK_SHADER_STAGE_COMPUTE_BIT);
    pipeline_info.layout = temporary.layout;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateComputePipelines(device_.handle(), VK_NULL_HANDLE, 1, &pipeline_info,
                                          nullptr, &temporary.pipeline),
              "vkCreateComputePipelines"));
    return uploader_.run([&](VkCommandBuffer commands) {
        constexpr ImageUse writing{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                   VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
        transition(vk, commands, noise_->handle(), use::nothing, writing);
        vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, temporary.pipeline);
        vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, temporary.layout, 0, 1,
                                   &set, 0, nullptr);
        const std::uint32_t groups = noise_->extent().width / 8;
        vk.vkCmdDispatch(commands, groups, groups, groups);
        transition(vk, commands, noise_->handle(), writing, use::sampling);
    });
}

Result<VkPipeline> Environment::fullscreen_pipeline(std::span<const std::uint32_t> fragment_code,
                                                    VkFormat format, bool background,
                                                    VkSampleCountFlagBits samples) const {
    ShaderModule vertex(device_);
    ShaderModule fragment(device_);
    NF_RETURN_IF_ERROR(vertex.load(fullscreen_vert));
    NF_RETURN_IF_ERROR(fragment.load(fragment_code));
    const std::array stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT),
                            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT)};
    PipelineParts parts;
    parts.info.stageCount = static_cast<std::uint32_t>(stages.size());
    parts.info.pStages = stages.data();
    parts.info.layout = layout_;
    parts.blend.attachmentCount = 1;
    parts.rendering.colorAttachmentCount = 1;
    parts.rendering.pColorAttachmentFormats = &format;
    parts.multisample.rasterizationSamples = samples;
    if (background) {
        // Only where nothing was drawn, which is infinitely far away.
        parts.depth.depthTestEnable = VK_TRUE;
        parts.depth.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        parts.rendering.depthAttachmentFormat = depth_format;
    }
    return parts.create(device_);
}

const Environment::Background* Environment::find_background(VkFormat format,
                                                            VkSampleCountFlagBits samples) const {
    const auto found = std::ranges::find_if(backgrounds_, [&](const Background& background) {
        return background.format == format && background.samples == samples;
    });
    return found == backgrounds_.end() ? nullptr : &*found;
}

Status Environment::prepare_background(VkFormat format, VkSampleCountFlagBits samples) {
    if (find_background(format, samples) != nullptr) {
        return {};
    }
    auto pipeline = fullscreen_pipeline(sky_frag, format, true, samples);
    if (!pipeline) {
        return pipeline.error();
    }
    backgrounds_.push_back({format, samples, pipeline.value()});
    return {};
}

Status Environment::create_shadow_pipelines() {
    ShaderModule fragment(device_);
    NF_RETURN_IF_ERROR(fragment.load(shadow_frag));
    const auto solid = shadow_pipeline(shadow_vert, nullptr);
    if (!solid) {
        return solid.error();
    }
    shadow_pipeline_ = solid.value();
    const auto cutout = shadow_pipeline(shadow_vert, &fragment);
    if (!cutout) {
        return cutout.error();
    }
    cutout_pipeline_ = cutout.value();
    return {};
}

Status Environment::prepare_shadows(std::span<const Batch> batches) {
    for (const Batch& batch : batches) {
        GpuShader* program = batch.material->program;
        const bool own = program != nullptr &&
                         ((batch.holes && program->shadow) || program->shadow_vertex.has_value());
        if (!own || program->shadow_pipeline != VK_NULL_HANDLE) {
            continue;
        }
        const auto pipeline =
            shadow_pipeline(material_shadow_vert, program->shadow ? &*program->shadow : nullptr,
                            program->shadow_vertex ? &*program->shadow_vertex : nullptr);
        if (!pipeline) {
            return pipeline.error();
        }
        program->shadow_pipeline = pipeline.value();
    }
    return {};
}

Result<VkPipeline> Environment::shadow_pipeline(std::span<const std::uint32_t> vertex_code,
                                                const ShaderModule* fragment,
                                                const ShaderModule* own_vertex) const {
    ShaderModule vertex(device_);
    NF_RETURN_IF_ERROR(vertex.load(vertex_code));
    std::vector stages{
        (own_vertex != nullptr ? *own_vertex : vertex).stage(VK_SHADER_STAGE_VERTEX_BIT)};
    if (fragment != nullptr) {
        stages.push_back(fragment->stage(VK_SHADER_STAGE_FRAGMENT_BIT));
    }
    const VkVertexInputBindingDescription binding{0, sizeof(geometry::Vertex),
                                                  VK_VERTEX_INPUT_RATE_VERTEX};
    std::vector<VkVertexInputAttributeDescription> attributes{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(geometry::Vertex, position)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(geometry::Vertex, uv)},
    };
    if (vertex_code.data() == material_shadow_vert) {
        attributes.push_back(
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(geometry::Vertex, normal)});
        attributes.push_back(
            {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(geometry::Vertex, colour)});
    }
    PipelineParts parts;
    parts.vertex_input.vertexBindingDescriptionCount = 1;
    parts.vertex_input.pVertexBindingDescriptions = &binding;
    parts.vertex_input.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(attributes.size());
    parts.vertex_input.pVertexAttributeDescriptions = attributes.data();
    parts.depth.depthTestEnable = VK_TRUE;
    parts.depth.depthWriteEnable = VK_TRUE;
    parts.depth.depthCompareOp = VK_COMPARE_OP_LESS;
    // Steep surfaces need more room, or else they shade themselves.
    parts.rasterization.depthBiasEnable = VK_TRUE;
    parts.rasterization.depthBiasSlopeFactor = 1.5F;
    parts.rendering.depthAttachmentFormat = depth_format;
    parts.info.pStages = stages.data();
    parts.info.layout = shadow_layout_;
    parts.info.stageCount = static_cast<std::uint32_t>(stages.size());
    return parts.create(device_);
}

void Environment::record_fullscreen(VkCommandBuffer commands, VkPipeline pipeline,
                                    VkImageView target, VkExtent2D area, const Job& job) const {
    const VolkDeviceTable& vk = device_.vk();
    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = target;
    attachment.imageLayout = use::drawing.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, area};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &attachment;
    vk.vkCmdBeginRendering(commands, &rendering);
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    set_area(vk, commands, {0, 0}, area);
    const std::array sets{job.scene, set_};
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0,
                               static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    const Constants constants{job.view, 0};
    vk.vkCmdPushConstants(commands, layout_, constant_stages, 0, sizeof(constants), &constants);
    vk.vkCmdDraw(commands, 3, 1, 0, 0);
    vk.vkCmdEndRendering(commands);
}

void Environment::record_sky(VkCommandBuffer commands, const Job& job) const {
    const VolkDeviceTable& vk = device_.vk();
    const VkImage image = sky_->handle();
    const VkExtent2D extent = sky_->extent();
    transition(vk, commands, image, sampled_before, use::drawing);
    record_fullscreen(commands, sky_pipeline_, sky_target_, extent, job);
    // Each level is a blurred copy of the one before, for rough surfaces and for fog.
    transition_level(vk, commands, image, 0, use::drawing, use::transfer_source);
    for (std::uint32_t level = 1; level < sky_levels_; ++level) {
        transition_level(vk, commands, image, level, use::drawing, use::transfer_target);
        const auto corner = [&](std::uint32_t of) {
            const VkExtent2D size = level_size(extent, of);
            return VkOffset3D{static_cast<std::int32_t>(size.width),
                              static_cast<std::int32_t>(size.height), 1};
        };
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
        blit.srcOffsets[1] = corner(level - 1);
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        blit.dstOffsets[1] = corner(level);
        vk.vkCmdBlitImage(commands, image, use::transfer_source.layout, image,
                          use::transfer_target.layout, 1, &blit, VK_FILTER_LINEAR);
        transition_level(vk, commands, image, level, use::transfer_target, use::transfer_source);
    }
    transition(vk, commands, image, use::transfer_source, use::sampling);
}

Vec4 Environment::behind_part(VkExtent2D extent) const {
    const VkExtent2D whole = behind_->extent();
    return {static_cast<float>(extent.width) / static_cast<float>(whole.width),
            static_cast<float>(extent.height) / static_cast<float>(whole.height),
            1.0F / static_cast<float>(extent.width), 1.0F / static_cast<float>(extent.height)};
}

void Environment::copy_behind(VkCommandBuffer commands, VkImage picture, VkExtent2D extent) const {
    const VolkDeviceTable& vk = device_.vk();
    const VkImage image = behind_->handle();
    transition(vk, commands, picture, use::drawing, use::transfer_source);
    transition(vk, commands, image, sampled_before, use::transfer_target);
    const auto blit = [&](VkImage from, std::uint32_t from_level, std::uint32_t to_level) {
        const auto corner = [&](std::uint32_t level) {
            const VkExtent2D size = level_size(extent, level);
            return VkOffset3D{static_cast<std::int32_t>(size.width),
                              static_cast<std::int32_t>(size.height), 1};
        };
        VkImageBlit part{};
        part.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, from_level, 0, 1};
        part.srcOffsets[1] = corner(from_level);
        part.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, to_level, 0, 1};
        part.dstOffsets[1] = corner(to_level);
        vk.vkCmdBlitImage(commands, from, use::transfer_source.layout, image,
                          use::transfer_target.layout, 1, &part, VK_FILTER_LINEAR);
    };
    blit(picture, 0, 0);
    for (std::uint32_t level = 1; level < behind_levels_; ++level) {
        transition_level(vk, commands, image, level - 1, use::transfer_target,
                         use::transfer_source);
        blit(image, level - 1, level);
    }
    transition_level(vk, commands, image, behind_levels_ - 1, use::transfer_target,
                     use::transfer_source);
    transition(vk, commands, image, use::transfer_source, use::sampling);
    transition(vk, commands, picture, use::transfer_source, use::redrawing);
}

void Environment::copy_depth(VkCommandBuffer commands, VkImage depth, VkImageView view,
                             VkExtent2D extent, VkSampleCountFlagBits samples, ImageUse use) const {
    const VolkDeviceTable& vk = device_.vk();
    const VkImage image = behind_depth_->handle();
    constexpr VkImageAspectFlags aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    if (samples == VK_SAMPLE_COUNT_1_BIT) {
        transition(vk, commands, depth, use, use::transfer_source, aspect);
        transition(vk, commands, image, sampled_before, use::transfer_target, aspect);
        VkImageCopy part{};
        part.srcSubresource = {aspect, 0, 0, 1};
        part.dstSubresource = {aspect, 0, 0, 1};
        part.extent = {extent.width, extent.height, 1};
        vk.vkCmdCopyImage(commands, depth, use::transfer_source.layout, image,
                          use::transfer_target.layout, 1, &part);
        transition(vk, commands, image, use::transfer_target, use::sampling, aspect);
        transition(vk, commands, depth, use::transfer_source, use, aspect);
        return;
    }
    // Several samples for each pixel. The first one is enough, and every GPU can give it.
    // Vulkan counts this as writing colours, even though it is depth.
    constexpr ImageUse resolving{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | depth_stages,
                                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    ImageUse reading = use;
    reading.stage |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    reading.access |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    transition(vk, commands, depth, use, reading, aspect);
    transition(vk, commands, image, sampled_before, resolving, aspect);
    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = view;
    attachment.imageLayout = use.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
    attachment.resolveImageView = behind_depth_->view();
    attachment.resolveImageLayout = resolving.layout;
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, extent};
    rendering.layerCount = 1;
    rendering.pDepthAttachment = &attachment;
    vk.vkCmdBeginRendering(commands, &rendering);
    vk.vkCmdEndRendering(commands);
    transition(vk, commands, image, resolving, use::sampling, aspect);
    transition(vk, commands, depth, reading, use, aspect);
}

void Environment::record_shadows(VkCommandBuffer commands, const Job& job,
                                 Profiler& profiler) const {
    const VolkDeviceTable& vk = device_.vk();
    transition(vk, commands, shadow_->handle(), sampled_before, drawing_depth,
               VK_IMAGE_ASPECT_DEPTH_BIT);
    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = shadow_->view();
    attachment.imageLayout = drawing_depth.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue.depthStencil = {1.0F, 0};
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, shadow_->extent()};
    rendering.layerCount = 1;
    rendering.pDepthAttachment = &attachment;
    vk.vkCmdBeginRendering(commands, &rendering);
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow_layout_, 0, 1,
                               &job.scene, 0, nullptr);
    const std::uint32_t size = shadow_resolution();
    VkPipeline bound = VK_NULL_HANDLE;
    for (std::uint32_t i = 0; i < cascade_count; ++i) {
        set_area(vk, commands,
                 {static_cast<std::int32_t>((i & 1U) * size),
                  static_cast<std::int32_t>((i >> 1U) * size)},
                 {size, size});
        const Constants constants{job.view, i};
        vk.vkCmdPushConstants(commands, shadow_layout_, constant_stages, 0, sizeof(constants),
                              &constants);
        const GpuMesh* bound_mesh = nullptr;
        for (const Batch& draw : job.shadows->at(i)) {
            const GpuShader* program = draw.material->program;
            const VkPipeline pipeline =
                program != nullptr && program->shadow_pipeline != VK_NULL_HANDLE
                    ? program->shadow_pipeline
                : draw.holes && program == nullptr ? cutout_pipeline_
                                                   : shadow_pipeline_;
            // The numbers and pictures of a material are only needed by its own shaders.
            const bool needs_material = draw.holes || pipeline != shadow_pipeline_;
            if (pipeline != bound) {
                bound = pipeline;
                vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            }
            if (needs_material) {
                vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                           shadow_layout_, 1, 1, &draw.material->descriptor, 0,
                                           nullptr);
            }
            if (draw.mesh != bound_mesh) {
                bound_mesh = draw.mesh;
                const VkBuffer vertices = draw.mesh->vertices.handle();
                const VkDeviceSize offset = 0;
                vk.vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &offset);
                vk.vkCmdBindIndexBuffer(commands, draw.mesh->indices.handle(), 0,
                                        VK_INDEX_TYPE_UINT32);
            }
            vk.vkCmdDrawIndexed(commands, draw.mesh->index_count, draw.count, 0, 0, draw.first);
            profiler.count(draw.mesh->index_count, draw.count);
        }
    }
    vk.vkCmdEndRendering(commands);
    transition(vk, commands, shadow_->handle(), drawing_depth, use::sampling,
               VK_IMAGE_ASPECT_DEPTH_BIT);
}

void Environment::record(VkCommandBuffer commands, const Job& job, Profiler& profiler) {
    const VolkDeviceTable& vk = device_.vk();
    const ViewData& view = *job.data;
    if (view.sun_light.w > 0.5F) {
        const bool cloudy = view.clouds.y > 0.0F;
        const VkExtent2D part = job.clouds;
        const bool same_size =
            part.width == painted_extent_.width && part.height == painted_extent_.height;
        const bool sky_ready = painted_sky_ && same_sky(*painted_sky_, view);
        // Clouds are lit by the sky.
        const bool clouds_ready = !cloudy || (sky_ready && painted_clouds_ && same_size &&
                                              same_clouds(*painted_clouds_, view));
        if (!sky_ready) {
            record_sky(commands, job);
            profiler.mark(commands, GpuPart::Sky);
            painted_sky_ = view;
            painted_clouds_.reset();
        }
        if (!clouds_ready) {
            transition(vk, commands, clouds_->handle(), sampled_before, use::drawing);
            record_fullscreen(commands, cloud_pipeline_, clouds_->view(), part, job);
            transition(vk, commands, clouds_->handle(), use::drawing, use::sampling);
            profiler.mark(commands, GpuPart::Clouds);
            painted_clouds_ = view;
            painted_extent_ = part;
        }
    }
    if (job.shadows != nullptr) {
        record_shadows(commands, job, profiler);
        profiler.mark(commands, GpuPart::Shadows);
    }
}

void Environment::record_background(VkCommandBuffer commands, VkFormat format,
                                    const Job& job) const {
    const VolkDeviceTable& vk = device_.vk();
    const Background* background = find_background(format, job.samples);
    if (background == nullptr) {
        return;
    }
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, background->pipeline);
    set_area(vk, commands, {0, 0}, job.extent);
    const std::array sets{job.scene, set_};
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0,
                               static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    const Constants constants{job.view, 0};
    vk.vkCmdPushConstants(commands, layout_, constant_stages, 0, sizeof(constants), &constants);
    vk.vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace nf::ray::vulkan
