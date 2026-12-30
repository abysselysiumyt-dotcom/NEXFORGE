// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

namespace nf::scene {

/// Adds a sky at the top level, with a sun, a moon, clouds and fog below it. Sun and moon
/// turn with the sky, so its rotation is the time of day.
Entity add_sky(Scene& scene);

/// The time that a sky with this rotation shows, in hours from 0 to 24. The sun is highest
/// at 12, and sets at 18.
[[nodiscard]] float time_of_day(Quat rotation);
/// How a sky is turned at a time. Any number of hours is fine: 25 is the same as 1.
[[nodiscard]] Quat sky_rotation(float hours);

} // namespace nf::scene
