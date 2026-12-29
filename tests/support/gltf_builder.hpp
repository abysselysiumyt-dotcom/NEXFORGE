// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/image.hpp"

#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace nf::test {

/// Puts a small GLB file together.
class GltfBuilder {
  public:
    /// Adds numbers to the binary part, and returns the index of their buffer view.
    template <typename T>
    std::size_t add(const std::vector<T>& numbers) {
        return add_bytes(numbers.data(), numbers.size() * sizeof(T));
    }
    std::size_t add_png(const Image& image) { return add(encode_png(image).value()); }
    void view_accessor(std::size_t view, int component, std::size_t count, std::string_view type,
                       std::string_view more = "") {
        accessors_ +=
            std::format(R"({}{{"bufferView":{},"componentType":{},"count":{},"type":"{}"{}}})",
                        accessors_.empty() ? "" : ",", view, component, count, type, more);
    }

    /// `rest` is everything apart from the buffers, for example "meshes" and "nodes".
    [[nodiscard]] std::string glb(const std::string& rest) const {
        std::string json =
            std::format(R"({{"asset":{{"version":"2.0"}},"buffers":[{{"byteLength":{}}}],)"
                        R"("bufferViews":[{}],"accessors":[{}],{}}})",
                        binary_.size(), views_, accessors_, rest);
        json.resize((json.size() + 3) / 4 * 4, ' ');
        std::string file = "glTF";
        const auto number = [&file](std::size_t value) {
            const auto narrow = static_cast<std::uint32_t>(value);
            file.append(reinterpret_cast<const char*>(&narrow), 4);
        };
        number(2);
        number(12 + 8 + json.size() + 8 + binary_.size());
        number(json.size());
        file += "JSON" + json;
        number(binary_.size());
        file += std::string("BIN\0", 4) + binary_;
        return file;
    }

  private:
    std::size_t add_bytes(const void* data, std::size_t size) {
        views_ += std::format(R"({}{{"buffer":0,"byteOffset":{},"byteLength":{}}})",
                              views_.empty() ? "" : ",", binary_.size(), size);
        binary_.append(static_cast<const char*>(data), size);
        binary_.resize((binary_.size() + 3) / 4 * 4, '\0');
        return count_++;
    }

    std::string binary_;
    std::string views_;
    std::string accessors_;
    std::size_t count_ = 0;
};

constexpr int gl_float = 5126;
constexpr int gl_ushort = 5123;

/// A red and green square of 2 x 2 m in the XY plane, one metre up, facing +Z. Its material
/// is metallic with roughness 0.25 and has a flat normal map.
inline std::string square_glb() {
    GltfBuilder builder;
    builder.view_accessor(builder.add<float>({-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}), gl_float, 4,
                          "VEC3", R"(,"min":[-1,-1,0],"max":[1,1,0])");
    builder.view_accessor(builder.add<float>({0, 1, 1, 1, 1, 0, 0, 0}), gl_float, 4, "VEC2");
    builder.view_accessor(builder.add<std::uint16_t>({0, 1, 2, 0, 2, 3}), gl_ushort, 6, "SCALAR");
    const std::size_t png = builder.add_png({2, 1, {255, 0, 0, 255, 0, 255, 0, 255}});
    const std::size_t flat = builder.add_png({1, 1, {128, 128, 255, 255}});
    return builder.glb(std::format(
        R"("images":[{{"bufferView":{},"mimeType":"image/png"}},)"
        R"({{"bufferView":{},"mimeType":"image/png"}}],)"
        R"("samplers":[{{"wrapS":33071,"wrapT":33648,"magFilter":9728}}],)"
        R"("textures":[{{"source":0,"sampler":0}},{{"source":1}}],)"
        R"("materials":[{{"name":"Paint","pbrMetallicRoughness":{{"baseColorTexture":{{"index":0}},)"
        R"("metallicFactor":1,"roughnessFactor":0.25}},"normalTexture":{{"index":1}}}}],)"
        R"("meshes":[{{"primitives":[{{"attributes":{{"POSITION":0,"TEXCOORD_0":1}},)"
        R"("indices":2,"material":0}}]}}],)"
        R"("nodes":[{{"children":[1],"translation":[0,1,0]}},{{"mesh":0}}],)"
        R"("scenes":[{{"nodes":[0]}}],"scene":0)",
        png, flat));
}

} // namespace nf::test
