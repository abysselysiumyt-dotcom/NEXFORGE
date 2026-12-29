// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/image.hpp"
#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/geometry/mesh_data.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nf::model {

struct Texture {
    std::size_t image = 0; ///< In Model::images.
    Wrap wrap_u = Wrap::Repeat;
    Wrap wrap_v = Wrap::Repeat;
    bool smooth = true;

    friend bool operator==(const Texture&, const Texture&) = default;
};

/// The glTF 2.0 material model. Pictures are multiplied with the numbers.
struct Material {
    std::string name;
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light.
    float metallic = 1.0F;
    float roughness = 1.0F;
    Vec3 emission;
    float normal_strength = 1.0F;
    float occlusion_strength = 1.0F;
    float alpha_cutoff = 0.0F; ///< Points of the colour picture below this are holes.
    bool double_sided = false;
    bool lit = true;

    std::optional<Texture> colour_map;             ///< sRGB
    std::optional<Texture> metallic_roughness_map; ///< Roughness in green, metallic in blue.
    std::optional<Texture> normal_map;
    std::optional<Texture> occlusion_map; ///< In red.
    std::optional<Texture> emission_map;  ///< sRGB
};

struct Part {
    std::size_t mesh = 0;     ///< In Model::meshes.
    std::size_t material = 0; ///< In Model::materials.
    Mat4 transform;           ///< To the model's space.
};

struct Bounds {
    Vec3 min;
    Vec3 max;
};

struct Model {
    std::vector<geometry::MeshData> meshes;
    std::vector<Material> materials;
    std::vector<Image> images;
    std::vector<Part> parts; ///< Never empty.
    Bounds bounds;           ///< Of all parts.
    /// What the file has that NEXFORGE does not show, in words for the user.
    std::vector<std::string> warnings;
};

/// Reads a glTF 2.0 model, as .glb or as .gltf with everything inside. Never opens another
/// file. Safe for files from strangers: damaged ones are errors.
[[nodiscard]] Result<Model> model_from_gltf(std::string_view file);

[[nodiscard]] Result<Model> load_model(const std::filesystem::path& path);

} // namespace nf::model
