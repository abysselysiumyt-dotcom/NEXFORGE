// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace nf::material {

/// How a surface goes together with what is behind it. The shaders count on this order.
enum class Blend {
    Opaque,
    Masked, ///< With holes.
    Translucent,
    Additive,      ///< Only adds light, like fire.
    Modulate,      ///< Like a coloured filter.
    AlphaComposite ///< Translucent, with colours that were already multiplied with the opacity.
};

/// What a surface does with light. The shaders count on this order.
enum class Shading {
    DefaultLit,
    Unlit,
    Subsurface, ///< Wax, jade or ice.
    Skin,
    ClearCoat, ///< Lacquer over something else, as on a car.
    Foliage,   ///< Leaves, paper and thin cloth: light comes through.
    Cloth,     ///< Velvet and wool, with fuzz.
    Thin       ///< Thin coloured glass.
};

/// How a transparent surface bends what is behind it. The shaders count on this order.
enum class Refraction {
    None,
    Index,  ///< The index of refraction: 1 is air, 1.33 water, 1.5 glass.
    Normal, ///< Only where a normal map bends the surface, so flat glass stays clear.
    Offset, ///< By a part of the picture.
};

/// What counts for a material as a whole.
struct Settings {
    Blend blend = Blend::Opaque;
    Shading shading = Shading::DefaultLit;
    bool double_sided = false;
    float mask_clip = 0.3333F; ///< With Blend::Masked, points below it are holes.
    bool dither_mask = false;  ///< The mask makes more or fewer points, like a fine grid.
    Refraction refraction = Refraction::None;
    bool casts_shadow = true;
    bool fully_rough = false;    ///< Ignores the roughness, and is faster.
    bool tangent_normals = true; ///< Otherwise normals are directions in the world.
    bool depth_test = true;      ///< Off: a transparent one is seen through everything.
    bool fog = true;             ///< A transparent one gets fog.
    bool wireframe = false;

    /// It is drawn after everything that is solid.
    [[nodiscard]] bool transparent() const {
        return blend != Blend::Opaque && blend != Blend::Masked;
    }

    friend bool operator==(const Settings&, const Settings&) = default;
};

/// What an input of the output node means with these settings.
struct OutputPin {
    bool used = true;
    std::string_view name; ///< Some change their meaning with the shading.
};
[[nodiscard]] OutputPin output_pin(const Settings& settings, std::string_view key);

} // namespace nf::material
