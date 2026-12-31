// SPDX-License-Identifier: Apache-2.0
#include "ui/logo.hpp"

#include "nexforge/core/math.hpp"

#include <array>
#include <span>

namespace nf::editor::ui {
namespace {

// Traced from the picture of the founder. Measured in widths of the logo, and clockwise, as
// ImGui wants it.
constexpr std::array<Vec2, 45> body{
    {{0.0032F, 0.0000F}, {0.2894F, 0.0262F}, {0.2989F, 0.0242F}, {0.2995F, 0.0049F},
     {0.3046F, 0.0003F}, {0.9971F, 0.0000F}, {1.0000F, 0.0035F}, {0.9061F, 0.0864F},
     {0.8935F, 0.0904F}, {0.7947F, 0.1077F}, {0.7555F, 0.1189F}, {0.7178F, 0.1330F},
     {0.6838F, 0.1503F}, {0.6536F, 0.1713F}, {0.6320F, 0.1918F}, {0.6139F, 0.2174F},
     {0.6029F, 0.2485F}, {0.6012F, 0.2848F}, {0.6084F, 0.3182F}, {0.6222F, 0.3467F},
     {0.6438F, 0.3737F}, {0.6718F, 0.3942F}, {0.7046F, 0.4074F}, {0.7578F, 0.4207F},
     {0.7613F, 0.4261F}, {0.7685F, 0.4532F}, {0.7673F, 0.4601F}, {0.2335F, 0.4607F},
     {0.2309F, 0.4572F}, {0.2413F, 0.4201F}, {0.2911F, 0.4089F}, {0.3268F, 0.3948F},
     {0.3573F, 0.3732F}, {0.3781F, 0.3478F}, {0.3927F, 0.3138F}, {0.3988F, 0.2770F},
     {0.3959F, 0.2401F}, {0.3844F, 0.2093F}, {0.3720F, 0.1915F}, {0.3593F, 0.1791F},
     {0.3254F, 0.1581F}, {0.2804F, 0.1402F}, {0.1526F, 0.0976F}, {0.0734F, 0.0665F},
     {0.0000F, 0.0023F}}};
constexpr std::array<Vec2, 11> base{{{0.8511F, 0.5284F},
                                     {0.8497F, 0.5321F},
                                     {0.8462F, 0.5333F},
                                     {0.1540F, 0.5333F},
                                     {0.1497F, 0.5315F},
                                     {0.1486F, 0.5275F},
                                     {0.1486F, 0.4869F},
                                     {0.1497F, 0.4826F},
                                     {0.1526F, 0.4811F},
                                     {0.8457F, 0.4811F},
                                     {0.8503F, 0.4834F}}};

void fill(ImDrawList& list, std::span<const Vec2> outline, ImVec2 corner, float width,
          ImU32 colour) {
    for (const Vec2 p : outline) {
        list.PathLineTo({corner.x + p.x * width, corner.y + p.y * width});
    }
    list.PathFillConcave(colour);
}

} // namespace

void draw_logo(ImDrawList& list, ImVec2 corner, float width, ImU32 colour) {
    fill(list, body, corner, width, colour);
    fill(list, base, corner, width, colour);
}

} // namespace nf::editor::ui
