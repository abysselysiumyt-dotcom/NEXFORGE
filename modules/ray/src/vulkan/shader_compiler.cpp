// SPDX-License-Identifier: Apache-2.0
#include "vulkan/shader_compiler.hpp"

#include "embedded/cloud_shape_glsl.hpp"
#include "embedded/environment_glsl.hpp"
#include "embedded/lighting_glsl.hpp"
#include "embedded/material_glsl.hpp"
#include "embedded/material_inputs_glsl.hpp"
#include "embedded/material_vertex_glsl.hpp"
#include "embedded/mesh_inputs_glsl.hpp"
#include "embedded/scene_glsl.hpp"
#include "embedded/surface_glsl.hpp"

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

#include <array>
#include <span>
#include <string>

namespace nf::ray::vulkan {
namespace {

std::string_view text_of(std::span<const unsigned char> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

struct File {
    std::string_view name;
    std::string_view text;
};

/// Finds the files that are part of the program, and the code of the material.
class Includer : public glslang::TShader::Includer {
  public:
    explicit Includer(std::string_view code)
        : files_{{{"scene.glsl", text_of(scene_glsl)},
                  {"mesh_inputs.glsl", text_of(mesh_inputs_glsl)},
                  {"environment.glsl", text_of(environment_glsl)},
                  {"cloud_shape.glsl", text_of(cloud_shape_glsl)},
                  {"lighting.glsl", text_of(lighting_glsl)},
                  {"surface.glsl", text_of(surface_glsl)},
                  {"material_inputs.glsl", text_of(material_inputs_glsl)},
                  {"MATERIAL_CODE", code}}} {}

    IncludeResult* includeLocal(const char* name, const char* /*includer*/,
                                std::size_t /*depth*/) override {
        for (const File& file : files_) {
            if (file.name == name) {
                return new IncludeResult(name, file.text.data(), file.text.size(), nullptr);
            }
        }
        return nullptr;
    }
    void releaseInclude(IncludeResult* result) override { delete result; }

  private:
    std::array<File, 8> files_;
};

/// glslang needs to be set up once per program.
struct Library {
    bool ready = glslang::InitializeProcess();
    Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    ~Library() {
        if (ready) {
            glslang::FinalizeProcess();
        }
    }
};

} // namespace

Result<std::vector<std::uint32_t>> compile_material(std::string_view code, MaterialStage stage) {
    static const Library library;
    if (!library.ready) {
        return make_error(ErrorCode::Unsupported, "The shader compiler cannot be started");
    }
    const bool moves = stage == MaterialStage::Vertex || stage == MaterialStage::ShadowVertex;
    const bool shadow = stage == MaterialStage::Shadow || stage == MaterialStage::ShadowVertex;
    const EShLanguage language = moves ? EShLangVertex : EShLangFragment;
    const std::string_view source = moves ? text_of(material_vertex_glsl) : text_of(material_glsl);
    const char* const text = source.data();
    const auto size = static_cast<int>(source.size());

    glslang::TShader shader(language);
    shader.setStringsWithLengths(&text, &size, 1);
    shader.setPreamble(shadow ? "#define MATERIAL_SHADOW\n" : "");
    shader.setEnvInput(glslang::EShSourceGlsl, language, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
    // In newer ones, "discard" needs a feature that not every GPU has.
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);
    constexpr auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    Includer includer(code);
    if (!shader.parse(GetDefaultResources(), 460, ECoreProfile, false, false, messages, includer)) {
        return make_error(ErrorCode::InvalidArgument, "The code of a material is wrong:\n{}",
                          shader.getInfoLog());
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages)) {
        return make_error(ErrorCode::InvalidArgument, "The code of a material is wrong:\n{}",
                          program.getInfoLog());
    }
    std::vector<std::uint32_t> words;
    glslang::GlslangToSpv(*program.getIntermediate(language), words);
    if (words.empty()) {
        return make_error(ErrorCode::Unsupported, "The shader compiler gave no result");
    }
    return words;
}

} // namespace nf::ray::vulkan
