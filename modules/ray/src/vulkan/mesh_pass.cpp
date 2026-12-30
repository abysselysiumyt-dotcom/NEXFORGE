// SPDX-License-Identifier: Apache-2.0
#include "vulkan/mesh_pass.hpp"

#include "shaders/mesh_frag.hpp"
#include "shaders/mesh_vert.hpp"
#include "vulkan/shader_module.hpp"

#include <array>
#include <cstddef>

namespace nf::ray::vulkan {
namespace {

constexpr VkShaderStageFlags constant_stages =
    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

} // namespace

Result<std::unique_ptr<MeshPass>> MeshPass::create(const Device& device, const SceneBuffers& scene,
                                                   const MaterialStore& materials,
                                                   VkDescriptorSetLayout environment,
                                                   VkFormat colour_format,
                                                   VkSampleCountFlagBits samples) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<MeshPass> pass(new MeshPass(device, colour_format));

    ShaderModule vertex(device);
    ShaderModule fragment(device);
    NF_RETURN_IF_ERROR(vertex.load(mesh_vert));
    NF_RETURN_IF_ERROR(fragment.load(mesh_frag));
    const std::array stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT),
                            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT)};

    const VkPushConstantRange constants{constant_stages, 0, 2 * sizeof(std::uint32_t)};
    const std::array set_layouts{scene.descriptor_layout(), materials.descriptor_layout(),
                                 environment};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = static_cast<std::uint32_t>(set_layouts.size());
    layout_info.pSetLayouts = set_layouts.data();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &constants;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreatePipelineLayout(device.handle(), &layout_info, nullptr, &pass->layout_),
              "vkCreatePipelineLayout"));

    const VkVertexInputBindingDescription binding{0, sizeof(geometry::Vertex),
                                                  VK_VERTEX_INPUT_RATE_VERTEX};
    constexpr VkFormat vec3_format = VK_FORMAT_R32G32B32_SFLOAT;
    const std::array<VkVertexInputAttributeDescription, 4> attributes{{
        {0, 0, vec3_format, offsetof(geometry::Vertex, position)},
        {1, 0, vec3_format, offsetof(geometry::Vertex, normal)},
        {2, 0, vec3_format, offsetof(geometry::Vertex, colour)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(geometry::Vertex, uv)},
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
    rasterization.lineWidth = 1.0F;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = samples;

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_GREATER; // Depth is reversed: larger is nearer.

    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;

    // Dynamic, so that resizing the output or drawing a mirrored object does not
    // need another pipeline.
    const std::array dynamic_states{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                    VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_CULL_MODE};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
    dynamic.pDynamicStates = dynamic_states.data();

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &pass->colour_format_;
    rendering.depthAttachmentFormat = depth_format;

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

MeshPass::~MeshPass() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

void MeshPass::record(VkCommandBuffer commands, VkExtent2D extent, VkDescriptorSet scene,
                      VkDescriptorSet environment, std::uint32_t view, std::uint32_t first_object,
                      std::span<const ResolvedDraw> draws) const {
    const VolkDeviceTable& vk = device_.vk();
    const VkViewport viewport{
        0.0F, 0.0F, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0F, 1.0F};
    const VkRect2D scissor{{0, 0}, extent};
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vk.vkCmdSetViewport(commands, 0, 1, &viewport);
    vk.vkCmdSetScissor(commands, 0, 1, &scissor);
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &scene, 0,
                               nullptr);
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 2, 1,
                               &environment, 0, nullptr);
    vk.vkCmdPushConstants(commands, layout_, constant_stages, 0, sizeof(view), &view);

    const GpuMaterial* bound_material = nullptr;
    const GpuMesh* bound_mesh = nullptr;
    std::uint32_t object = first_object;
    for (const ResolvedDraw& draw : draws) {
        const DrawItem& item = *draw.item;
        // Mirroring an object turns its triangles around.
        vk.vkCmdSetFrontFace(commands, determinant3(item.transform) < 0.0F
                                           ? VK_FRONT_FACE_CLOCKWISE
                                           : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        vk.vkCmdSetCullMode(commands,
                            item.surface.double_sided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
        if (draw.material != bound_material) {
            bound_material = draw.material;
            vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 1, 1,
                                       &draw.material->descriptor, 0, nullptr);
        }
        if (draw.mesh != bound_mesh) {
            bound_mesh = draw.mesh;
            const VkBuffer vertices = draw.mesh->vertices.handle();
            const VkDeviceSize offset = 0;
            vk.vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &offset);
            vk.vkCmdBindIndexBuffer(commands, draw.mesh->indices.handle(), 0, VK_INDEX_TYPE_UINT32);
        }
        vk.vkCmdDrawIndexed(commands, draw.mesh->index_count, 1, 0, 0, object++);
    }
}

} // namespace nf::ray::vulkan
