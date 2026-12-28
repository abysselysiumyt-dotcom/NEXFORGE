// SPDX-License-Identifier: Apache-2.0
#include "nexforge/platform/executable.hpp"

#include <system_error>

#ifdef _WIN32
#include <string>
#include <windows.h>
#endif

namespace nf::platform {

Result<std::filesystem::path> executable_directory() {
#ifdef _WIN32
    // Windows limits paths to 32767 characters.
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) {
        return make_error(ErrorCode::Platform, "Cannot find the program's own folder");
    }
    path.resize(length);
    return std::filesystem::path(path).parent_path();
#else
    std::error_code error;
    const auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error) {
        return make_error(ErrorCode::Platform, "Cannot find the program's own folder");
    }
    return path.parent_path();
#endif
}

} // namespace nf::platform
