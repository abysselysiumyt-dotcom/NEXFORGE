// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_pass.hpp"

#include "vulkan/particle_data.hpp"

#include "shaders/particle_frag.hpp"
#include "shaders/particle_vert.hpp"
#include "vulkan/shader_module.hpp"

#include <array>

namespace nf::ray::vulkan {
namespace {

struct Constants {
    std::uint32_t view;
    std::uint32_t emitter;
    std::uint32_t trail;
};

constexpr VkShaderStageFlags constant_stages =
    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

} // namespace

Result<std::unique_ptr<ParticlePass>>
ParticlePass::create(const Device& device, const SceneBuffers& scene,
                     VkDescriptorSetLayout environment, VkDescriptorSetLayout picture,
                     const ParticleSimulation& simulation, VkFormat colour_format,
                     VkSampleCountFlagBits samples) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<ParticlePass> pass(new ParticlePass(device));

    ShaderModule vertex(device);
    ShaderModule fragment(device);
    NF_RETURN_IF_ERROR(vertex.load(particle_vert));
    NF_RETURN_IF_ERROR(fragment.load(particle_frag));
    const std::array stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT),
                            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT)};

    const VkPushConstantRange constants{constant_stages, 0, sizeof(Constants)};
    const std::array sets{scene.descriptor_layout(), environment, picture,
                          simulation.descriptor_layout()};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = static_cast<std::uint32_t>(sets.size());
    layout_info.pSetLayouts = sets.data();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &constants;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreatePipelineLayout(device.handle(), &layout_info, nullptr, &pass->layout_),
              "vkCreatePipelineLayout"));

    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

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
    multisample.rasterizationSamples = samples;

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE; // Without writing, since they are see-through.
    depth.depthCompareOp = VK_COMPARE_OP_GREATER;

    VkPipelineColorBlendAttachmentState attachment{};
    attachment.blendEnable = VK_TRUE;
    // The colour already contains the opacity. So one draw can both cover and add light.
    attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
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
    rendering.pColorAttachmentFormats = &colour_format;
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
    input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    NF_RETURN_IF_ERROR(check(vk.vkCreateGraphicsPipelines(device.handle(), VK_NULL_HANDLE, 1, &info,
                                                          nullptr, &pass->trail_pipeline_),
                             "vkCreateGraphicsPipelines"));
    return pass;
}

ParticlePass::~ParticlePass() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vk.vkDestroyPipeline(device_.handle(), trail_pipeline_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

void ParticlePass::record(VkCommandBuffer commands, VkDescriptorSet scene,
                          VkDescriptorSet environment, VkDescriptorSet points, std::uint32_t view,
                          std::span<const ParticleDraw> draws, Profiler& profiler) const {
    const VolkDeviceTable& vk = device_.vk();
    const std::array sets{scene, environment};
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0,
                               static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 3, 1, &points, 0,
                               nullptr);
    for (const ParticleDraw& draw : draws) {
        const Constants constants{view, draw.emitter, draw.trail ? 1U : 0U};
        vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                             draw.trail ? trail_pipeline_ : pipeline_);
        vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 2, 1,
                                   &draw.picture, 0, nullptr);
        vk.vkCmdPushConstants(commands, layout_, constant_stages, 0, sizeof(constants), &constants);
        const std::uint32_t vertices = draw.trail ? trail_points * 2 : 6;
        vk.vkCmdDraw(commands, vertices, draw.instances, 0, 0);
        profiler.count(draw.trail ? (vertices - 2) * 3 : 6, draw.instances);
    }
}

} // namespace nf::ray::vulkan
