// SPDX-License-Identifier: Apache-2.0
#include "vulkan/water_pass.hpp"

#include "shaders/underwater_frag.hpp"
#include "shaders/underwater_vert.hpp"
#include "shaders/water_frag.hpp"
#include "shaders/water_vert.hpp"
#include "vulkan/shader_module.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace nf::ray::vulkan {
namespace {

struct Constants {
    std::uint32_t view;
    std::uint32_t water;
};

constexpr VkShaderStageFlags constant_stages =
    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

} // namespace

WaterData water_data(const Water& water, const Vec4& eye, bool slow) {
    WaterData data;
    const float depth = std::max(water.depth, 0.0F);
    data.centre = {water.centre.x, water.centre.y, water.centre.z, depth};
    data.area = {water.axis.x, water.axis.y, std::max(water.half_size.x, 1e-3F),
                 std::max(water.half_size.y, 1e-3F)};
    data.colour = {water.colour.x, water.colour.y, water.colour.z, std::max(water.clarity, 1e-3F)};
    data.look = {water.foam, water.pinch, water.wave_height, water.light_net};
    for (std::size_t i = 0; i < Water::wave_count; ++i) {
        const WaterWave& wave = water.waves.at(i);
        data.waves.at(i) = {wave.turn.x, wave.turn.y, wave.height, wave.phase};
    }

    // Near the camera, the surface has the finest cells.
    const float dx = eye.x - water.centre.x;
    const float dz = eye.z - water.centre.z;
    Vec2 near{dx * water.axis.x + dz * water.axis.y, dz * water.axis.x - dx * water.axis.y};
    if (eye.w < 0.5F) { // Parallel projections see everything from equally far away.
        near = {};
    }
    const Vec2 eye_place = near;
    if (!water.endless) {
        near = {std::clamp(near.x, -data.area.z, data.area.z),
                std::clamp(near.y, -data.area.w, data.area.w)};
    }
    const std::uint32_t cells = slow ? 96 : 256;
    const float above = std::abs(eye.y - water.centre.y);
    const float away =
        eye.w < 0.5F ? 20.0F : std::hypot(eye_place.x - near.x, eye_place.y - near.y, above);
    const float reach =
        water.endless ? std::max(20'000.0F, above * 400.0F)
                      : std::max(data.area.z + std::abs(near.x), data.area.w + std::abs(near.y));
    const float half = static_cast<float>(cells) * 0.5F;
    const float cell = std::max(away * 0.01F, 0.03F) * 128.0F / half;
    // The place of line i is a * sinh(b * i / half). Finds the b that reaches the end.
    const float wanted = reach / (half * cell); // sinh(b) / b
    float growth = 0.01F;
    if (wanted > 1.0001F) {
        float low = 0.01F;
        float high = 30.0F;
        for (int i = 0; i < 40; ++i) {
            growth = 0.5F * (low + high);
            (std::sinh(growth) / growth < wanted ? low : high) = growth;
        }
    }
    data.grid = {reach / std::sinh(growth), growth, near.x, near.y};
    data.counts = {cells, water.endless ? 1U : 0U, 0U, 0U};
    const std::size_t points = std::size_t{water.ripple_columns} * water.ripple_rows;
    if (points > 0 && water.ripples.size() == points) {
        data.ripple_size = water.ripple_size;
        data.counts[2] = water.ripple_columns;
        data.counts[3] = water.ripple_rows;
    }
    data.mirror_steps = slow ? 12 : 32;
    return data;
}

Result<std::unique_ptr<WaterPass>> WaterPass::create(const Device& device,
                                                     const SceneBuffers& scene,
                                                     VkDescriptorSetLayout environment,
                                                     VkFormat colour_format,
                                                     VkSampleCountFlagBits samples) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<WaterPass> pass(new WaterPass(device));

    ShaderModule surface_vertex(device);
    ShaderModule surface_fragment(device);
    ShaderModule inside_vertex(device);
    ShaderModule inside_fragment(device);
    NF_RETURN_IF_ERROR(surface_vertex.load(water_vert));
    NF_RETURN_IF_ERROR(surface_fragment.load(water_frag));
    NF_RETURN_IF_ERROR(inside_vertex.load(underwater_vert));
    NF_RETURN_IF_ERROR(inside_fragment.load(underwater_frag));

    const VkPushConstantRange constants{constant_stages, 0, sizeof(Constants)};
    const std::array sets{scene.descriptor_layout(), environment};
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
    // It mixes itself with what is behind, so it covers it.
    VkPipelineColorBlendAttachmentState attachment{};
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

    const auto create = [&](const ShaderModule& vertex, const ShaderModule& fragment, bool surface,
                            VkPipeline& out) {
        const std::array stages{vertex.stage(VK_SHADER_STAGE_VERTEX_BIT),
                                fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT)};
        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        input_assembly.topology =
            surface ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineDepthStencilStateCreateInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth.depthTestEnable = surface ? VK_TRUE : VK_FALSE;
        depth.depthWriteEnable = depth.depthTestEnable;
        depth.depthCompareOp = VK_COMPARE_OP_GREATER;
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
        return check(
            vk.vkCreateGraphicsPipelines(device.handle(), VK_NULL_HANDLE, 1, &info, nullptr, &out),
            "vkCreateGraphicsPipelines");
    };
    NF_RETURN_IF_ERROR(create(surface_vertex, surface_fragment, true, pass->surface_));
    NF_RETURN_IF_ERROR(create(inside_vertex, inside_fragment, false, pass->inside_));
    return pass;
}

WaterPass::~WaterPass() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), surface_, nullptr);
    vk.vkDestroyPipeline(device_.handle(), inside_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
}

void WaterPass::record(VkCommandBuffer commands, VkDescriptorSet scene, VkDescriptorSet environment,
                       std::uint32_t view, std::span<const WaterDraw> draws,
                       Profiler& profiler) const {
    const VolkDeviceTable& vk = device_.vk();
    const std::array sets{scene, environment};
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0,
                               static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    for (const WaterDraw& draw : draws) {
        const Constants constants{view, draw.water};
        vk.vkCmdPushConstants(commands, layout_, constant_stages, 0, sizeof(constants), &constants);
        vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, inside_);
        vk.vkCmdDraw(commands, 3, 1, 0, 0);
        vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, surface_);
        // The rows of the grid, and for water with an end its sides and bottom.
        const std::uint32_t rows = draw.cells + (draw.endless ? 0U : 5U);
        vk.vkCmdDraw(commands, 2 * (draw.cells + 1), rows, 0, 0);
        profiler.count(6 * draw.cells, rows);
    }
}

} // namespace nf::ray::vulkan
