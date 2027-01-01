// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/settings.hpp"

namespace nf::material {

OutputPin output_pin(const Settings& settings, std::string_view key) {
    using enum Shading;
    const Shading shading = settings.shading;
    const bool modulate = settings.blend == Blend::Modulate;
    const bool lit = shading != Unlit && !modulate;
    const bool transparent = settings.transparent();
    if (key == "colour") {
        return {lit || (modulate && shading != Unlit), "Base colour"};
    }
    if (key == "metallic") {
        return {lit, "Metallic"};
    }
    if (key == "specular") {
        return {lit, "Specular"};
    }
    if (key == "roughness") {
        return {(lit && !settings.fully_rough) ||
                    (transparent && settings.refraction != Refraction::None),
                "Roughness"};
    }
    if (key == "anisotropy" || key == "tangent") {
        return {lit && !settings.fully_rough && (shading == DefaultLit || shading == ClearCoat),
                key == "tangent" ? "Tangent" : "Anisotropy"};
    }
    if (key == "glow") {
        return {true, "Emissive colour"};
    }
    if (key == "opacity") {
        const bool inside = shading == Subsurface || shading == Skin;
        return {transparent || inside, inside && !transparent ? "Opacity (density)" : "Opacity"};
    }
    if (key == "opacity_mask") {
        return {settings.blend == Blend::Masked, "Opacity mask"};
    }
    if (key == "normal") {
        return {lit, "Normal"};
    }
    if (key == "offset") {
        return {true, "World position offset"};
    }
    if (key == "subsurface") {
        const bool used = lit && (shading == Subsurface || shading == Skin || shading == Foliage ||
                                  shading == Cloth || (shading == Thin && transparent));
        return {used, shading == Cloth  ? "Fuzz colour"
                      : shading == Thin ? "Transmittance colour"
                                        : "Subsurface colour"};
    }
    if (key == "custom") {
        return {lit && (shading == ClearCoat || shading == Cloth),
                shading == ClearCoat ? "Clear coat"
                : shading == Cloth   ? "Cloth"
                                     : "Custom data 0"};
    }
    if (key == "custom2") {
        return {lit && shading == ClearCoat,
                shading == ClearCoat ? "Clear coat roughness" : "Custom data 1"};
    }
    if (key == "occlusion") {
        return {lit, "Ambient occlusion"};
    }
    if (key == "refraction") {
        const bool used = transparent && !modulate && settings.refraction != Refraction::None;
        return {used, settings.refraction == Refraction::Index    ? "Refraction (index)"
                      : settings.refraction == Refraction::Offset ? "Refraction (offset)"
                                                                  : "Refraction"};
    }
    if (key == "depth_offset") {
        return {!transparent, "Pixel depth offset"};
    }
    return {false, key};
}

} // namespace nf::material
