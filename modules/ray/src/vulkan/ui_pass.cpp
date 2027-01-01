// SPDX-License-Identifier: Apache-2.0
#include "vulkan/ui_pass.hpp"

#include "shaders/ui_frag.hpp"
#include "shaders/ui_vert.hpp"
#include "vulkan/shader_module.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace nf::ray::vulkan {
namespace {

/// Makes sure that the buffer has room for `size` bytes.
Status reserve(const Device& device, std::optional<Buffer>& buffer, VkDeviceSize size,
               VkBufferUsageFlags usage) {
    if (size == 0 || (buffer && buffer->size() >= size)) {
        return {};
    }
    // Some extra, so that slowly growing interfaces do not reallocate every frame.
    auto created = Buffer::create(device, size + size / 2, usage, BufferMemory::Upload);
    if (!created) {
        return created.error();
    }
    buffer.reset();
    buffer.emplace(std::move(created).value());
    return {};
}

/// Limits a clip rectangle to the picture. The result may have no area.
VkRect2D to_scissor(const UiCommand& command, VkExtent2D extent) {
    const auto limit = [](float value, std::uint32_t max) {
        return static_cast<std::int32_t>(std::clamp(value, 0.0F, static_cast<float>(max)));
    };
    const std::int32_t left = limit(std::floor(command.clip_min.x), extent.width);
    const std::int32_t top = limit(std::floor(command.clip_min.y), extent.height);
    const std::int32_t right = limit(std::ceil(command.clip_max.x), extent.width);
    const std::int32_t bottom = limit(std::ceil(command.clip_max.y), extent.height);
    return {{left, top},
            {static_cast<std::uint32_t>(std::max(right - left, 0)),
             static_cast<std::uint32_t>(std::max(bottom - top, 0))}};
}

} // namespace

Result<std::unique_ptr<UiPass>> UiPass::create(const Device& device, const TextureStore& textures,
                                               VkFormat colour_format) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<UiPass> pass(new UiPass(device, textures, colour_format));

    ShaderModule vertex(device);
    ShaderModule fragment(device);
    NF_RETURN_IF_ERROR(vertex.load(ui_vert));
    NF_RETURN_IF_ERROR(fragment.load(ui_frag));
    const std::array stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT),
                            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT)};

    const VkPushConstantRange constants{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Vec2)};
    const VkDescriptorSetLayout texture_layout = textures.descriptor_layout();
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &texture_layout;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &constants;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreatePipelineLayout(device.handle(), &layout_info, nullptr, &pass->layout_),
              "vkCreatePipelineLayout"));

    const VkVertexInputBindingDescription binding{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const std::array<VkVertexInputAttributeDescription, 3> attributes{{
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, position)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, uv)},
        {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(UiVertex, colour)},
    }};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
    vertex_input.pVertexAttributeDescriptions = attributes.data();

    VkPipelineInputAssemblyStateCreateInfo input_assembly{};
    input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.lineWidth = 1.0F;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

    VkPipelineColorBlendAttachmentState attachment{};
    attachment.blendEnable = VK_TRUE;
    attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;

    const std::array dynamic_states{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
    dynamic.pDynamicStates = dynamic_states.data();

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &pass->colour_format_;
    rendering.depthAttachmentFormat = depth_format; // Present but not used.

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = static_cast<std::uint32_t>(stages.size());
    info.pStages = stages.data();
    info.pVertexInputState = &vertex_input;
    info.pInputAssemblyState = &input_assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = pass->layout_;
    NF_RETURN_IF_ERROR(check(vk.vkCreateGraphicsPipelines(device.handle(), VK_NULL_HANDLE, 1, &info,
                                                          nullptr, &pass->pipeline_),
                             "vkCreateGraphicsPipelines"));
    return pass;
}

UiPass::~UiPass() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

Status UiPass::validate(const UiDrawData& ui) const {
    for (const UiDrawList& list : ui.lists) {
        for (const UiCommand& command : list.commands) {
            if (textures_.find_shown(command.texture) == nullptr) {
                return make_error(ErrorCode::NotFound,
                                  "The interface uses a texture that does not exist");
            }
            const std::uint64_t end = std::uint64_t{command.first_index} + command.index_count;
            if (end > list.indices.size() || command.vertex_offset > list.vertices.size()) {
                return make_error(ErrorCode::InvalidArgument,
                                  "An interface command refers to triangles that do not exist");
            }
        }
    }
    return {};
}

Status UiPass::upload(const UiDrawData& ui, std::size_t frame) {
    VkDeviceSize vertex_bytes = 0;
    VkDeviceSize index_bytes = 0;
    for (const UiDrawList& list : ui.lists) {
        vertex_bytes += list.vertices.size_bytes();
        index_bytes += list.indices.size_bytes();
    }
    FrameBuffers& buffers = buffers_[frame];
    NF_RETURN_IF_ERROR(
        reserve(device_, buffers.vertices, vertex_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
    NF_RETURN_IF_ERROR(
        reserve(device_, buffers.indices, index_bytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));

    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    for (const UiDrawList& list : ui.lists) {
        if (list.vertices.empty() || list.indices.empty()) {
            continue;
        }
        NF_RETURN_IF_ERROR(buffers.vertices->write(list.vertices.data(), vertex_offset,
                                                   list.vertices.size_bytes()));
        NF_RETURN_IF_ERROR(
            buffers.indices->write(list.indices.data(), index_offset, list.indices.size_bytes()));
        vertex_offset += list.vertices.size_bytes();
        index_offset += list.indices.size_bytes();
    }
    return {};
}

void UiPass::record(VkCommandBuffer commands, VkExtent2D extent, const UiDrawData& ui,
                    std::size_t frame, Profiler& profiler) const {
    const FrameBuffers& buffers = buffers_[frame];
    if (!buffers.vertices || !buffers.indices) {
        return; // Nothing was ever uploaded.
    }
    const VolkDeviceTable& vk = device_.vk();
    const auto width = static_cast<float>(extent.width);
    const auto height = static_cast<float>(extent.height);
    const VkViewport viewport{0.0F, 0.0F, width, height, 0.0F, 1.0F};
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vk.vkCmdSetViewport(commands, 0, 1, &viewport);
    const Vec2 clip_from_pixels{2.0F / width, 2.0F / height};
    vk.vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                          sizeof(clip_from_pixels), &clip_from_pixels);
    const VkBuffer vertex_buffer = buffers.vertices->handle();
    const VkDeviceSize no_offset = 0;
    vk.vkCmdBindVertexBuffers(commands, 0, 1, &vertex_buffer, &no_offset);
    vk.vkCmdBindIndexBuffer(commands, buffers.indices->handle(), 0, VK_INDEX_TYPE_UINT16);

    std::uint32_t first_index = 0;
    std::uint32_t first_vertex = 0;
    for (const UiDrawList& list : ui.lists) {
        if (list.vertices.empty() || list.indices.empty()) {
            continue; // upload() skips these as well.
        }
        for (const UiCommand& command : list.commands) {
            const VkRect2D scissor = to_scissor(command, extent);
            if (scissor.extent.width == 0 || scissor.extent.height == 0) {
                continue;
            }
            vk.vkCmdSetScissor(commands, 0, 1, &scissor);
            const VkDescriptorSet texture = textures_.find_shown(command.texture)->descriptor;
            vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1,
                                       &texture, 0, nullptr);
            vk.vkCmdDrawIndexed(commands, command.index_count, 1, first_index + command.first_index,
                                static_cast<std::int32_t>(first_vertex + command.vertex_offset), 0);
            profiler.count(command.index_count);
        }
        first_index += static_cast<std::uint32_t>(list.indices.size());
        first_vertex += static_cast<std::uint32_t>(list.vertices.size());
    }
}

} // namespace nf::ray::vulkan
