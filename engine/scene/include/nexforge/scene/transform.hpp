// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

#include <optional>

namespace nf::scene {

/// Applied in the order scale, rotation, position.
struct Transform {
    Vec3 position;
    Quat rotation;
    Vec3 scale{1.0F, 1.0F, 1.0F};

    [[nodiscard]] Mat4 matrix() const;
    /// All numbers are finite and the rotation has a length of about 1.
    [[nodiscard]] bool valid() const;

    friend bool operator==(const Transform&, const Transform&) = default;
};

/// Splits a matrix into a Transform. A Transform cannot express shear, so that part
/// is lost. Mirroring becomes a negative Z scale. Returns nothing when the matrix
/// flattens an axis, since the rotation is then unknown.
[[nodiscard]] std::optional<Transform> decompose(const Mat4& m);

} // namespace nf::scene
