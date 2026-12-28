// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/log.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace nf {
namespace {

/// True when stderr is a terminal that understands ANSI colour codes.
bool stderr_supports_colour() {
    if (std::getenv("NO_COLOR") != nullptr) {
        return false;
    }
#ifdef _WIN32
    if (_isatty(_fileno(stderr)) == 0) {
        return false;
    }
    HANDLE console = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode = 0;
    return GetConsoleMode(console, &mode) != 0 &&
           SetConsoleMode(console, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
    return isatty(STDERR_FILENO) != 0;
#endif
}

std::string_view colour_for(LogLevel level) {
    switch (level) {
    case LogLevel::Trace:
    case LogLevel::Debug:
        return "\x1b[90m";
    case LogLevel::Info:
        return "";
    case LogLevel::Warning:
        return "\x1b[33m";
    case LogLevel::Error:
        return "\x1b[31m";
    case LogLevel::Critical:
        return "\x1b[1;31m";
    }
    return "";
}

} // namespace

std::string_view to_string(LogLevel level) {
    switch (level) {
    case LogLevel::Trace:
        return "TRACE";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warning:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Critical:
        return "FATAL";
    }
    return "?";
}

std::string_view source_file_name(const std::source_location& where) {
    const std::string_view path = where.file_name();
    const auto separator = path.find_last_of("/\\");
    return separator == std::string_view::npos ? path : path.substr(separator + 1);
}

std::string display_path(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::string format_record(const LogRecord& record) {
    const auto time = std::chrono::floor<std::chrono::milliseconds>(record.time);
    std::string line = std::format("{:%H:%M:%S}Z {:>5} [{}] {}", time, to_string(record.level),
                                   record.category, record.message);
    if (record.level >= LogLevel::Warning) {
        line += std::format(" ({}:{})", source_file_name(record.where), record.where.line());
    }
    return line;
}

ConsoleSink::ConsoleSink() : use_colour_(stderr_supports_colour()) {}

void ConsoleSink::write(const LogRecord& record) {
    std::string line = format_record(record);
    const std::string_view colour = use_colour_ ? colour_for(record.level) : std::string_view{};
    if (!colour.empty()) {
        line = std::format("{}{}\x1b[0m", colour, line);
    }
    line += '\n';
    std::fwrite(line.data(), 1, line.size(), stderr);
}

void ConsoleSink::flush() { std::fflush(stderr); }

Result<std::shared_ptr<FileSink>> FileSink::create(const std::filesystem::path& path) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return make_error(ErrorCode::Io, "Cannot open log file '{}' for writing",
                          display_path(path));
    }
    return std::shared_ptr<FileSink>(new FileSink(std::move(stream)));
}

void FileSink::write(const LogRecord& record) {
    stream_ << format_record(record) << '\n';
    // Keep the lines that matter most if the process dies next.
    if (record.level >= LogLevel::Error) {
        stream_.flush();
    }
}

void FileSink::flush() { stream_.flush(); }

void MemorySink::write(const LogRecord& record) {
    if (capacity_ == 0) {
        return;
    }
    const std::scoped_lock lock(mutex_);
    if (records_.size() == capacity_) {
        records_.pop_front();
    }
    records_.push_back(record);
    ++revision_;
}

void MemorySink::clear() {
    const std::scoped_lock lock(mutex_);
    records_.clear();
    ++revision_;
}

std::vector<LogRecord> MemorySink::snapshot() const {
    const std::scoped_lock lock(mutex_);
    return {records_.begin(), records_.end()};
}

void Logger::add_sink(std::shared_ptr<LogSink> sink) {
    NF_VERIFY(sink != nullptr, "sink must not be null");
    const std::scoped_lock lock(mutex_);
    sinks_.push_back(std::move(sink));
}

void Logger::remove_sink(const std::shared_ptr<LogSink>& sink) {
    const std::scoped_lock lock(mutex_);
    std::erase(sinks_, sink);
}

void Logger::write(LogLevel level, std::string_view category, std::string_view message,
                   std::source_location where) {
    if (!enabled(level)) {
        return;
    }
    const LogRecord record{level, std::string(category), std::string(message),
                           std::chrono::system_clock::now(), where};
    const std::scoped_lock lock(mutex_);
    for (const auto& sink : sinks_) {
        sink->write(record);
    }
}

void Logger::flush() {
    const std::scoped_lock lock(mutex_);
    for (const auto& sink : sinks_) {
        sink->flush();
    }
}

Logger& default_logger() {
    static Logger logger;
    return logger;
}

namespace log {

void error(std::string_view category, const Error& error) {
    default_logger().write(LogLevel::Error, category,
                           std::format("{}: {}", to_string(error.code), error.message),
                           error.where);
}

} // namespace log
} // namespace nf
