// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/format.hpp"
#include "nexforge/core/result.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace nf {

enum class LogLevel { Trace, Debug, Info, Warning, Error, Critical };

[[nodiscard]] std::string_view to_string(LogLevel level);

/// The file name without its directories.
[[nodiscard]] std::string_view source_file_name(const std::source_location& where);

/// A path as UTF-8 text for messages. Unlike path::string(), this cannot throw
/// on Windows when the path has characters outside the system code page.
[[nodiscard]] std::string display_path(const std::filesystem::path& path);

struct LogRecord {
    LogLevel level = LogLevel::Info;
    std::string category;
    std::string message;
    std::chrono::system_clock::time_point time;
    std::source_location where;
};

/// "14:03:27.512Z  INFO  [ray] message". Times are UTC. Warnings and above
/// also show the source location.
[[nodiscard]] std::string format_record(const LogRecord& record);

/// Receives log records. The Logger serialises calls, so a sink is never
/// entered from two threads at once through the same Logger.
class LogSink {
  public:
    LogSink() = default;
    LogSink(const LogSink&) = delete;
    LogSink& operator=(const LogSink&) = delete;
    virtual ~LogSink() = default;

    virtual void write(const LogRecord& record) = 0;
    virtual void flush() {}
};

/// Writes to stderr, in colour when it is a terminal and NO_COLOR is not set.
class ConsoleSink final : public LogSink {
  public:
    ConsoleSink();
    void write(const LogRecord& record) override;
    void flush() override;

  private:
    bool use_colour_ = false;
};

/// Writes to a file, replacing what was there.
class FileSink final : public LogSink {
  public:
    [[nodiscard]] static Result<std::shared_ptr<FileSink>>
    create(const std::filesystem::path& path);
    void write(const LogRecord& record) override;
    void flush() override;

  private:
    explicit FileSink(std::ofstream stream) : stream_(std::move(stream)) {}
    std::ofstream stream_;
};

/// Keeps the most recent records in memory. The Studio console will read from
/// this; tests use it to inspect what was logged.
class MemorySink final : public LogSink {
  public:
    explicit MemorySink(std::size_t capacity) : capacity_(capacity) {}
    void write(const LogRecord& record) override;
    /// Safe to call from any thread.
    [[nodiscard]] std::vector<LogRecord> snapshot() const;
    void clear();
    /// Changes whenever the contents do. Cheap, so call it before snapshot().
    [[nodiscard]] std::uint64_t revision() const { return revision_.load(); }

  private:
    mutable std::mutex mutex_;
    std::deque<LogRecord> records_;
    std::size_t capacity_;
    std::atomic<std::uint64_t> revision_{0};
};

/// Thread-safe. Records below the minimum level are dropped before formatting.
class Logger {
  public:
    void add_sink(std::shared_ptr<LogSink> sink);
    void remove_sink(const std::shared_ptr<LogSink>& sink);

    void set_level(LogLevel level) { level_.store(level, std::memory_order_relaxed); }
    [[nodiscard]] LogLevel level() const { return level_.load(std::memory_order_relaxed); }
    [[nodiscard]] bool enabled(LogLevel level) const { return level >= this->level(); }

    void write(LogLevel level, std::string_view category, std::string_view message,
               std::source_location where = std::source_location::current());
    void flush();

  private:
    std::mutex mutex_;
    std::vector<std::shared_ptr<LogSink>> sinks_;
    std::atomic<LogLevel> level_{LogLevel::Info};
};

/// The process-wide logger. It has no sinks until the application adds one.
[[nodiscard]] Logger& default_logger();

namespace log {

template <typename... Args>
void message(LogLevel level, std::string_view category,
             LocatedFormat<std::type_identity_t<Args>...> text, Args&&... args) {
    Logger& logger = default_logger();
    if (logger.enabled(level)) {
        logger.write(level, category, std::format(text.format, std::forward<Args>(args)...),
                     text.where);
    }
}

template <typename... Args>
void debug(std::string_view category, LocatedFormat<std::type_identity_t<Args>...> text,
           Args&&... args) {
    message<Args...>(LogLevel::Debug, category, text, std::forward<Args>(args)...);
}
template <typename... Args>
void info(std::string_view category, LocatedFormat<std::type_identity_t<Args>...> text,
          Args&&... args) {
    message<Args...>(LogLevel::Info, category, text, std::forward<Args>(args)...);
}
template <typename... Args>
void warning(std::string_view category, LocatedFormat<std::type_identity_t<Args>...> text,
             Args&&... args) {
    message<Args...>(LogLevel::Warning, category, text, std::forward<Args>(args)...);
}
template <typename... Args>
void error(std::string_view category, LocatedFormat<std::type_identity_t<Args>...> text,
           Args&&... args) {
    message<Args...>(LogLevel::Error, category, text, std::forward<Args>(args)...);
}

/// Logs an Error at the place it was created, not where it was handled.
void error(std::string_view category, const Error& error);

} // namespace log
} // namespace nf
