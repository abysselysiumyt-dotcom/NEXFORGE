// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <format>
#include <source_location>
#include <type_traits>

namespace nf {

/// A format string that also records where it was written.
///
/// Lets functions take `("text {}", args...)` and still know the caller's file
/// and line without a macro. The format string is checked at compile time.
template <typename... Args>
struct LocatedFormat {
    std::format_string<Args...> format;
    std::source_location where;

    template <typename Text>
        requires std::is_convertible_v<const Text &, std::string_view>
    consteval LocatedFormat(const Text &text,
                            std::source_location location = std::source_location::current())
        : format(text), where(location) {}
};

} // namespace nf
