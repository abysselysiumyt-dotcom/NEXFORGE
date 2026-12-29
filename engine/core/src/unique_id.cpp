// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/unique_id.hpp"

#include <charconv>
#include <format>
#include <random>

namespace nf::detail {

Random128 random_id() {
    // Asks the operating system, so there is no seed that two computers could share.
    static thread_local std::random_device device;
    const auto random64 = [] { return (std::uint64_t{device()} << 32U) | std::uint64_t{device()}; };
    Random128 id{0, 0};
    while ((id.high | id.low) == 0) {
        id = {random64(), random64()};
    }
    return id;
}

std::optional<Random128> parse_id(std::string_view text) {
    if (text.size() != 32) {
        return std::nullopt;
    }
    const auto parse_half = [](std::string_view half, std::uint64_t& value) {
        const char* end = half.data() + half.size();
        const auto [parsed_to, error] = std::from_chars(half.data(), end, value, 16);
        return error == std::errc{} && parsed_to == end;
    };
    Random128 id{0, 0};
    if (!parse_half(text.substr(0, 16), id.high) || !parse_half(text.substr(16), id.low) ||
        (id.high | id.low) == 0) {
        return std::nullopt;
    }
    return id;
}

std::string id_text(Random128 id) { return std::format("{:016x}{:016x}", id.high, id.low); }

} // namespace nf::detail
