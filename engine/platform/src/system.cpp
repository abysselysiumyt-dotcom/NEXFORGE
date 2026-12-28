// SPDX-License-Identifier: Apache-2.0
#include "nexforge/platform/system.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <cstdio>
#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
// Needs windows.h first.
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace nf::platform {
namespace {

#ifdef _WIN32
std::wstring to_wide(const std::string& text) { return path_from_utf8(text).wstring(); }
#endif

/// Empty when the variable is not set.
std::filesystem::path path_from_environment(const char* name) {
#ifdef _WIN32
    const wchar_t* value = _wgetenv(to_wide(name).c_str());
#else
    const char* value = std::getenv(name);
#endif
    return value != nullptr ? std::filesystem::path(value) : std::filesystem::path();
}

} // namespace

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

Result<std::filesystem::path> home_directory() {
#ifdef _WIN32
    const auto home = path_from_environment("USERPROFILE");
#else
    const auto home = path_from_environment("HOME");
#endif
    std::error_code error;
    if (home.empty() || !std::filesystem::is_directory(home, error)) {
        return make_error(ErrorCode::Platform, "Cannot find the user's folder");
    }
    return home;
}

Result<std::filesystem::path> settings_directory() {
#ifdef _WIN32
    std::filesystem::path base = path_from_environment("APPDATA");
#else
    std::filesystem::path base = path_from_environment("XDG_CONFIG_HOME");
#endif
    if (base.empty()) {
        const auto home = home_directory();
        if (!home) {
            return home.error();
        }
        base = home.value() / ".config";
    }
    const std::filesystem::path directory = base / "NEXFORGE";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        return make_error(ErrorCode::Io, "Cannot create '{}'", display_path(directory));
    }
    return directory;
}

std::vector<std::string> command_line([[maybe_unused]] int argc,
                                      [[maybe_unused]] const char* const* argv) {
    std::vector<std::string> arguments;
#ifdef _WIN32
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; wide != nullptr && i < count; ++i) {
        const std::wstring text = wide[i];
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                             nullptr, 0, nullptr, nullptr);
        std::string utf8(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(),
                            size, nullptr, nullptr);
        arguments.push_back(std::move(utf8));
    }
    LocalFree(wide);
#else
    for (int i = 1; i < argc; ++i) {
        arguments.emplace_back(argv[i]);
    }
#endif
    return arguments;
}

std::uint32_t process_id() {
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<std::uint32_t>(getpid());
#endif
}

bool process_running(std::uint32_t id) {
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, id);
    if (process == nullptr) {
        // It may belong to another user.
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    // Signal 0 only checks.
    return id != 0 && (kill(static_cast<pid_t>(id), 0) == 0 || errno == EPERM);
#endif
}

void show_fatal_error(const std::string& title, const std::string& message) {
    std::fprintf(stderr, "%s: %s\n", title.c_str(), message.c_str());
#ifdef _WIN32
    MessageBoxW(nullptr, to_wide(message).c_str(), to_wide(title).c_str(), MB_OK | MB_ICONERROR);
#endif
}

} // namespace nf::platform
