// SPDX-License-Identifier: Apache-2.0
#include "vulkan/shader_store.hpp"

#include "vulkan/shader_compiler.hpp"

namespace nf::ray::vulkan {

Result<ShaderHandle> ShaderStore::add(std::string_view code, bool holes) {
    auto shader = std::make_unique<GpuShader>(device_);
    const auto colour = compile_material(code, MaterialStage::Colour);
    if (!colour) {
        return colour.error();
    }
    NF_RETURN_IF_ERROR(shader->colour.load(colour.value()));
    if (holes) {
        const auto shadow = compile_material(code, MaterialStage::Shadow);
        if (!shadow) {
            return shadow.error();
        }
        shader->shadow.emplace(device_);
        NF_RETURN_IF_ERROR(shader->shadow->load(shadow.value()));
    }
    return shaders_.insert(std::move(shader));
}

Status ShaderStore::remove(ShaderHandle handle, std::uint64_t last_submitted_frame) {
    const GpuShader* shader = find(handle);
    if (shader == nullptr) {
        return make_error(ErrorCode::NotFound, "The shader does not exist or was destroyed");
    }
    if (shader->users > 0) {
        return make_error(ErrorCode::InvalidArgument, "A material still uses this shader");
    }
    auto removed = shaders_.remove(handle);
    retired_.push_back({std::move(*removed), last_submitted_frame});
    return {};
}

void ShaderStore::collect(std::uint64_t last_finished_frame) {
    std::erase_if(retired_, [last_finished_frame](const Retired& retired) {
        return retired.last_frame <= last_finished_frame;
    });
}

} // namespace nf::ray::vulkan
