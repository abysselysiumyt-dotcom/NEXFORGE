// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <source_location>
#include <string_view>

namespace nf {

/// Logs a critical message, flushes the log and aborts.
[[noreturn]] void panic(std::string_view message,
                        std::source_location where = std::source_location::current());

} // namespace nf

/// Checks a programming invariant in every build type.
/// Use Result for failures that can happen in a correct program.
#define NF_VERIFY(condition, message)                                                              \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            ::nf::panic("Verification failed: " #condition ": " message);                          \
        }                                                                                          \
    } while (false)
