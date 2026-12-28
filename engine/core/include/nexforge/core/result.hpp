// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/assert.hpp"
#include "nexforge/core/format.hpp"

#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace nf {

enum class ErrorCode {
    InvalidArgument, ///< The caller passed something unusable.
    NotFound,        ///< A file, device or name does not exist.
    Unsupported,     ///< This machine or driver lacks a required capability.
    Io,              ///< Reading or writing failed.
    Platform,        ///< The operating system or window system failed.
    Graphics,        ///< A graphics API call failed.
};

[[nodiscard]] std::string_view to_string(ErrorCode code);

/// Describes an expected failure and where it was detected.
struct Error {
    ErrorCode code;
    std::string message;
    std::source_location where;

    /// "graphics: vkCreateDevice failed (device.cpp:120)"
    [[nodiscard]] std::string describe() const;
};

template <typename... Args>
[[nodiscard]] Error make_error(ErrorCode code, LocatedFormat<std::type_identity_t<Args>...> text,
                               Args &&...args) {
    return Error{code, std::format(text.format, std::forward<Args>(args)...), text.where};
}

/// Holds either a value or an Error. NEXFORGE uses this instead of exceptions
/// for failures that callers are expected to handle.
template <typename T>
class [[nodiscard]] Result {
  public:
    Result(T value) : state_(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : state_(std::in_place_index<1>, std::move(error)) {}

    [[nodiscard]] bool ok() const { return state_.index() == 0; }
    explicit operator bool() const { return ok(); }

    [[nodiscard]] T &value() & {
        NF_VERIFY(ok(), "value() called on a failed Result");
        return *std::get_if<0>(&state_);
    }
    [[nodiscard]] const T &value() const & {
        NF_VERIFY(ok(), "value() called on a failed Result");
        return *std::get_if<0>(&state_);
    }
    [[nodiscard]] T &&value() && { return std::move(value()); }

    [[nodiscard]] const Error &error() const {
        NF_VERIFY(!ok(), "error() called on a successful Result");
        return *std::get_if<1>(&state_);
    }

  private:
    std::variant<T, Error> state_;
};

/// Success, or an Error.
template <>
class [[nodiscard]] Result<void> {
  public:
    Result() = default;
    Result(Error error) : error_(std::move(error)) {}

    [[nodiscard]] bool ok() const { return !error_.has_value(); }
    explicit operator bool() const { return ok(); }

    [[nodiscard]] const Error &error() const {
        NF_VERIFY(!ok(), "error() called on a successful Result");
        return *error_;
    }

  private:
    std::optional<Error> error_;
};

using Status = Result<void>;

} // namespace nf

/// Returns the error from the enclosing function if `expression` failed.
#define NF_RETURN_IF_ERROR(expression)                                                             \
    do {                                                                                           \
        if (auto nf_status = (expression); !nf_status.ok()) {                                      \
            return nf_status.error();                                                              \
        }                                                                                          \
    } while (false)
