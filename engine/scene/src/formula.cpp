// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/formula.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string>

namespace nf::scene {
namespace {

using Op = FormulaStep::Op;

constexpr std::array<FormulaName, formula_variable_count> variables{{
    {"age", "Seconds since the particle appeared"},
    {"life", "The same from 0 (new) to 1 (gone)"},
    {"lifetime", "How many seconds it lives"},
    {"time", "Seconds since the emitter began"},
    {"random", "From 0 to 1, different for each particle"},
    {"random2", "Another one"},
    {"random3", "And another"},
    {"index", "The number of the particle: 0, 1, 2 ..."},
    {"x", "Where it is, seen from the emitter"},
    {"y", "The same upwards"},
    {"z", "The same to the front"},
    {"vx", "How fast it is along X"},
    {"vy", "How fast it is upwards"},
    {"vz", "How fast it is along Z"},
    {"speed", "How fast it is in any direction"},
    {"size", "Its size in metres"},
}};

struct Function {
    Op op;
    std::size_t arguments;
};
constexpr std::array functions{
    FormulaName{"sin", "sin(x), with x in radians"},
    FormulaName{"cos", "cos(x)"},
    FormulaName{"abs", "abs(x): without its sign"},
    FormulaName{"sqrt", "sqrt(x): square root"},
    FormulaName{"floor", "floor(x): rounded down"},
    FormulaName{"fract", "fract(x): what is after the point"},
    FormulaName{"exp", "exp(x)"},
    FormulaName{"sign", "sign(x): -1, 0 or 1"},
    FormulaName{"min", "min(a, b)"},
    FormulaName{"max", "max(a, b)"},
    FormulaName{"step", "step(edge, x): 0 below the edge, 1 above"},
    FormulaName{"clamp", "clamp(x, low, high)"},
    FormulaName{"mix", "mix(a, b, part): from a to b"},
    FormulaName{"smoothstep", "smoothstep(low, high, x): softly from 0 to 1"},
};
constexpr std::array function_steps{
    Function{Op::Sin, 1},   Function{Op::Cos, 1},   Function{Op::Abs, 1},  Function{Op::Sqrt, 1},
    Function{Op::Floor, 1}, Function{Op::Fract, 1}, Function{Op::Exp, 1},  Function{Op::Sign, 1},
    Function{Op::Min, 2},   Function{Op::Max, 2},   Function{Op::Step, 2}, Function{Op::Clamp, 3},
    Function{Op::Mix, 3},   Function{Op::Smooth, 3}};
static_assert(functions.size() == function_steps.size());

/// Reads from left to right, and calls itself for what binds more strongly.
class Parser {
  public:
    explicit Parser(std::string_view text) : text_(text) {}

    [[nodiscard]] bool sum() {
        if (!product()) {
            return false;
        }
        for (;;) {
            if (take('+')) {
                if (!product() || !add(Op::Add, -1)) {
                    return false;
                }
            } else if (take('-')) {
                if (!product() || !add(Op::Subtract, -1)) {
                    return false;
                }
            } else {
                return true;
            }
        }
    }
    [[nodiscard]] bool whole() {
        if (!sum()) {
            return false;
        }
        if (take('<')) {
            return sum() && add(Op::Less, -1);
        }
        if (take('>')) {
            return sum() && add(Op::Greater, -1);
        }
        return true;
    }
    [[nodiscard]] bool take(char wanted) {
        skip();
        if (at_ < text_.size() && text_[at_] == wanted) {
            ++at_;
            return true;
        }
        return false;
    }
    [[nodiscard]] bool finished() {
        skip();
        return at_ == text_.size();
    }
    [[nodiscard]] bool add(Op op, int change, float number = 0.0F) {
        steps.push_back({op, number});
        depth_ += change;
        if (steps.size() > max_formula_steps || depth_ > static_cast<int>(max_formula_depth)) {
            return fail("The formula is too long");
        }
        return true;
    }
    [[nodiscard]] std::string rest() {
        skip();
        return std::string(text_.substr(at_, 12));
    }

    std::vector<FormulaStep> steps;
    std::string problem;

  private:
    bool fail(std::string what) {
        if (problem.empty()) {
            problem = std::move(what);
        }
        return false;
    }
    void skip() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t')) {
            ++at_;
        }
    }
    bool product() {
        if (!sign()) {
            return false;
        }
        for (;;) {
            const Op op = take('*')   ? Op::Multiply
                          : take('/') ? Op::Divide
                          : take('%') ? Op::Modulo
                                      : Op::Number;
            if (op == Op::Number) {
                return true;
            }
            if (!sign() || !add(op, -1)) {
                return false;
            }
        }
    }
    bool sign() {
        // Each one calls this again, so somebody could end the program with a thousand of them.
        if (++nested_ > 40) {
            return fail("The formula is too long");
        }
        const bool negative = take('-');
        const bool fine = negative ? sign() && add(Op::Negate, 0) : power();
        --nested_;
        return fine;
    }
    bool power() {
        if (!value()) {
            return false;
        }
        return !take('^') || (sign() && add(Op::Power, -1));
    }
    bool value() {
        if (take('(')) {
            return whole() && (take(')') || fail("A bracket is not closed"));
        }
        skip();
        if (at_ >= text_.size()) {
            return fail("Something is missing at the end");
        }
        const char first = text_[at_];
        if ((first >= '0' && first <= '9') || first == '.') {
            float number = 0.0F;
            const auto [end, error] =
                std::from_chars(text_.data() + at_, text_.data() + text_.size(), number);
            if (error != std::errc{} || !std::isfinite(number)) {
                return fail("A number cannot be read");
            }
            at_ = static_cast<std::size_t>(end - text_.data());
            return add(Op::Number, 1, number);
        }
        const std::size_t begin = at_;
        const auto letter = [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   c == '_';
        };
        while (at_ < text_.size() && letter(text_[at_])) {
            ++at_;
        }
        std::string name(text_.substr(begin, at_ - begin));
        std::ranges::transform(name, name.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        });
        if (name.empty()) {
            return fail(std::format("\"{}\" does not belong here", first));
        }
        if (name == "pi") {
            return add(Op::Number, 1, 3.14159265F);
        }
        const auto variable = std::ranges::find(variables, name, &FormulaName::name);
        if (variable != variables.end()) {
            return add(Op::Variable, 1, static_cast<float>(variable - variables.begin()));
        }
        const auto function = std::ranges::find(functions, name, &FormulaName::name);
        if (function == functions.end()) {
            return fail(std::format("\"{}\" is not known", name));
        }
        const Function& known =
            function_steps.at(static_cast<std::size_t>(function - functions.begin()));
        bool fine = take('(');
        for (std::size_t i = 0; fine && i < known.arguments; ++i) {
            fine = (i == 0 || take(',')) && whole();
        }
        if (!fine || !take(')')) {
            return fail(std::format("It is written like this: {}", function->help));
        }
        return add(known.op, 1 - static_cast<int>(known.arguments));
    }

    std::string_view text_;
    std::size_t at_ = 0;
    int depth_ = 0;
    int nested_ = 0;
};

} // namespace

std::span<const FormulaName> formula_variables() { return variables; }
std::span<const FormulaName> formula_functions() { return functions; }

Result<std::vector<FormulaStep>> compile_formula(std::string_view text, std::size_t components) {
    Parser parser(text);
    for (std::size_t i = 0;; ++i) {
        const bool fine = parser.whole() && parser.add(Op::Store, -1, static_cast<float>(i));
        if (fine && parser.finished() && (i == 0 || i + 1 == components)) {
            break;
        }
        if (!fine) {
            return make_error(ErrorCode::InvalidArgument, "{}", parser.problem);
        }
        if (!parser.take(',')) {
            return parser.finished()
                       ? make_error(ErrorCode::InvalidArgument,
                                    "It needs one formula, or {} with commas between", components)
                       : make_error(ErrorCode::InvalidArgument, "\"{}\" does not belong here",
                                    parser.rest());
        }
        if (i + 1 >= components) {
            return components == 1
                       ? make_error(ErrorCode::InvalidArgument, "This needs only one formula")
                       : make_error(ErrorCode::InvalidArgument, "This needs only {} formulas",
                                    components);
        }
    }
    return std::move(parser.steps);
}

Vec3 run_formula(std::span<const FormulaStep> steps, const FormulaValues& values) {
    std::array<float, max_formula_depth + 3> stack{};
    std::size_t top = 0; // The number of values on it.
    std::array<float, 3> result{};
    for (const FormulaStep& step : steps) {
        const auto at = [&](std::size_t back) -> float& { return stack.at(top - back); };
        const auto two = [&](float value) {
            --top;
            at(1) = value;
        };
        const auto three = [&](float value) {
            top -= 2;
            at(1) = value;
        };
        switch (step.op) {
        case Op::Number:
            ++top;
            at(1) = step.number;
            break;
        case Op::Variable:
            ++top;
            at(1) = values.at(static_cast<std::size_t>(step.number));
            break;
        case Op::Add:
            two(at(2) + at(1));
            break;
        case Op::Subtract:
            two(at(2) - at(1));
            break;
        case Op::Multiply:
            two(at(2) * at(1));
            break;
        case Op::Divide:
            two(at(1) == 0.0F ? 0.0F : at(2) / at(1));
            break;
        case Op::Power:
            two(std::pow(std::abs(at(2)), at(1)));
            break;
        case Op::Modulo:
            two(at(1) == 0.0F ? 0.0F : at(2) - at(1) * std::floor(at(2) / at(1)));
            break;
        case Op::Negate:
            at(1) = -at(1);
            break;
        case Op::Less:
            two(at(2) < at(1) ? 1.0F : 0.0F);
            break;
        case Op::Greater:
            two(at(2) > at(1) ? 1.0F : 0.0F);
            break;
        case Op::Sin:
            at(1) = std::sin(at(1));
            break;
        case Op::Cos:
            at(1) = std::cos(at(1));
            break;
        case Op::Abs:
            at(1) = std::abs(at(1));
            break;
        case Op::Sqrt:
            at(1) = std::sqrt(std::max(at(1), 0.0F));
            break;
        case Op::Floor:
            at(1) = std::floor(at(1));
            break;
        case Op::Fract:
            at(1) = at(1) - std::floor(at(1));
            break;
        case Op::Exp:
            at(1) = std::exp(std::min(at(1), 60.0F));
            break;
        case Op::Sign:
            at(1) = at(1) > 0.0F ? 1.0F : at(1) < 0.0F ? -1.0F : 0.0F;
            break;
        case Op::Min:
            two(std::min(at(2), at(1)));
            break;
        case Op::Max:
            two(std::max(at(2), at(1)));
            break;
        case Op::Step:
            two(at(1) >= at(2) ? 1.0F : 0.0F);
            break;
        case Op::Clamp:
            three(std::min(std::max(at(3), at(2)), at(1)));
            break;
        case Op::Mix:
            three(at(3) + (at(2) - at(3)) * at(1));
            break;
        case Op::Smooth: {
            const float wide = at(2) - at(3);
            const float t = std::clamp(wide == 0.0F ? 0.0F : (at(1) - at(3)) / wide, 0.0F, 1.0F);
            three(t * t * (3.0F - 2.0F * t));
            break;
        }
        case Op::Store: {
            const float value = at(1);
            --top;
            // The first one counts for all until the others come.
            for (std::size_t i = static_cast<std::size_t>(step.number); i < result.size(); ++i) {
                result.at(i) = std::isfinite(value) ? std::clamp(value, -1e6F, 1e6F) : 0.0F;
            }
            break;
        }
        }
    }
    return {result[0], result[1], result[2]};
}

} // namespace nf::scene
