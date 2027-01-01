// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace nf::scene {

/// What a formula can calculate with. In the order of the numbers in particle_motion.glsl.
enum class FormulaVariable : std::uint8_t {
    Age,      ///< Of the particle, in seconds.
    Life,     ///< The same from 0 to 1.
    Lifetime, ///< How old it gets, in seconds.
    Time,     ///< Since the emitter began, in seconds.
    Random,   ///< From 0 to 1, different for each particle.
    Random2,
    Random3,
    Index, ///< The number of the particle: 0, 1, 2 and so on.
    X,     ///< Where it is, seen from the emitter.
    Y,
    Z,
    SpeedX, ///< Written vx, vy, vz.
    SpeedY,
    SpeedZ,
    Speed,
    Size,
};
inline constexpr std::size_t formula_variable_count = 16;
struct FormulaName {
    const char* name;
    const char* help;
};
[[nodiscard]] std::span<const FormulaName> formula_variables();
[[nodiscard]] std::span<const FormulaName> formula_functions();

/// One step of a formula on a stack of numbers. In the order of the shader.
struct FormulaStep {
    enum class Op : std::uint8_t {
        Number,
        Variable, ///< `number` is its FormulaVariable.
        Add,
        Subtract,
        Multiply,
        Divide,
        Power,
        Modulo,
        Negate,
        Less,
        Greater,
        Sin,
        Cos,
        Abs,
        Sqrt,
        Floor,
        Fract,
        Exp,
        Sign,
        Min,
        Max,
        Step,
        Clamp,
        Mix,
        Smooth, ///< smoothstep()
        Store,  ///< Takes the result. `number` is for which component: 0 to 2.
    } op = Op::Number;
    float number = 0.0F;

    friend bool operator==(const FormulaStep&, const FormulaStep&) = default;
};
inline constexpr std::size_t max_formula_steps = 64;
inline constexpr std::size_t max_formula_depth = 12;

/// Reads "sin(age * 3) * 0.5", or several separated by commas for the parts of a direction or a
/// colour. One alone counts for all parts. Errors say what is wrong in words for the user.
[[nodiscard]] Result<std::vector<FormulaStep>> compile_formula(std::string_view text,
                                                               std::size_t components);

using FormulaValues = std::array<float, formula_variable_count>;
/// Works like the shader. Never gives anything that is not a finite number.
[[nodiscard]] Vec3 run_formula(std::span<const FormulaStep> steps, const FormulaValues& values);

} // namespace nf::scene
