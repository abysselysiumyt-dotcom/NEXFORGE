// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/log.hpp"
#include "nexforge/core/result.hpp"

namespace nf {

std::string_view to_string(ErrorCode code) {
    switch (code) {
    case ErrorCode::InvalidArgument:
        return "invalid argument";
    case ErrorCode::NotFound:
        return "not found";
    case ErrorCode::Unsupported:
        return "unsupported";
    case ErrorCode::Io:
        return "io";
    case ErrorCode::Platform:
        return "platform";
    case ErrorCode::Graphics:
        return "graphics";
    }
    return "unknown";
}

std::string Error::describe() const {
    return std::format("{}: {} ({}:{})", to_string(code), message, source_file_name(where),
                       where.line());
}

} // namespace nf
