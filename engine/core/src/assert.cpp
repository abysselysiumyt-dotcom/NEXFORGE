// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/assert.hpp"

#include "nexforge/core/log.hpp"

#include <cstdlib>

namespace nf {

void panic(std::string_view message, std::source_location where) {
    Logger& logger = default_logger();
    logger.write(LogLevel::Critical, "core", message, where);
    logger.flush();
    std::abort();
}

} // namespace nf
