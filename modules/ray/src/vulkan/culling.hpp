// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

namespace nf::ray::vulkan {

/// Around something, to find out quickly whether it can be seen at all.
struct Ball {
    Vec3 centre;
    float radius = 0.0F;
};

/// The ball after a matrix was applied. It can get larger than necessary, but never too small.
[[nodiscard]] Ball transformed(const Ball& ball, const Mat4& matrix);

/// Whether anything of the ball could be in the picture. Rarely says yes for something that is
/// just outside, and never says no for something inside.
[[nodiscard]] bool in_view(const Mat4& clip_from_world, const Ball& ball);

} // namespace nf::ray::vulkan
