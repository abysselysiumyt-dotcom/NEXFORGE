// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"

#include "nexforge/core/log.hpp"

#include <fstream>
#include <system_error>

namespace nf {

std::filesystem::path path_from_utf8(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

Result<std::string> read_file(const std::filesystem::path& path, std::uintmax_t max_size) {
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return make_error(ErrorCode::NotFound, "'{}' does not exist", display_path(path));
    }
    if (!std::filesystem::is_regular_file(path, error)) {
        return make_error(ErrorCode::Io, "'{}' is not a file", display_path(path));
    }
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return make_error(ErrorCode::Io, "Cannot read '{}'", display_path(path));
    }
    if (size > max_size) {
        return make_error(ErrorCode::Unsupported, "'{}' is too large: {} bytes, the limit is {}",
                          display_path(path), size, max_size);
    }
    std::ifstream file(path, std::ios::binary);
    std::string data(static_cast<std::size_t>(size), '\0');
    file.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (!file) {
        return make_error(ErrorCode::Io, "Cannot read '{}'", display_path(path));
    }
    return data;
}

Status write_file_atomic(const std::filesystem::path& path, std::string_view data) {
    // In the same folder, because a rename to another drive is not one step.
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    std::error_code error;
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(data.data(), static_cast<std::streamsize>(data.size()));
        file.close();
        if (!file) {
            std::filesystem::remove(temporary, error);
            return make_error(ErrorCode::Io, "Cannot write '{}'", display_path(temporary));
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return make_error(ErrorCode::Io, "Cannot replace '{}'", display_path(path));
    }
    return {};
}

} // namespace nf
