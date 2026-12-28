// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/log.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

TEST_CASE("Logger drops records below its level") {
    nf::Logger logger;
    const auto sink = std::make_shared<nf::MemorySink>(8);
    logger.add_sink(sink);
    logger.set_level(nf::LogLevel::Warning);
    logger.write(nf::LogLevel::Info, "test", "dropped");
    logger.write(nf::LogLevel::Warning, "test", "kept");

    const auto records = sink->snapshot();
    REQUIRE(records.size() == 1);
    CHECK(records[0].message == "kept");
    CHECK(records[0].category == "test");
}

TEST_CASE("A removed sink receives nothing more") {
    nf::Logger logger;
    const auto sink = std::make_shared<nf::MemorySink>(8);
    logger.add_sink(sink);
    logger.write(nf::LogLevel::Info, "test", "first");
    logger.remove_sink(sink);
    logger.write(nf::LogLevel::Info, "test", "second");
    CHECK(sink->snapshot().size() == 1);
}

TEST_CASE("MemorySink keeps the newest records") {
    nf::Logger logger;
    const auto sink = std::make_shared<nf::MemorySink>(2);
    logger.add_sink(sink);
    for (const char* message : {"a", "b", "c"}) {
        logger.write(nf::LogLevel::Info, "test", message);
    }
    const auto records = sink->snapshot();
    REQUIRE(records.size() == 2);
    CHECK(records[0].message == "b");
    CHECK(records[1].message == "c");
}

TEST_CASE("log functions format and record the caller") {
    const auto sink = std::make_shared<nf::MemorySink>(4);
    nf::default_logger().add_sink(sink);
    nf::log::warning("test", "{} of {}", 2, 3);
    nf::log::error("test", nf::make_error(nf::ErrorCode::Io, "disk full"));
    nf::default_logger().remove_sink(sink);

    const auto records = sink->snapshot();
    REQUIRE(records.size() == 2);
    CHECK(records[0].message == "2 of 3");
    CHECK(nf::source_file_name(records[0].where) == "test_log.cpp");
    CHECK(records[1].message == "io: disk full");
    CHECK(records[1].where.line() == records[0].where.line() + 1);
}

TEST_CASE("Records are formatted in UTC") {
    nf::LogRecord record;
    record.category = "ray";
    record.message = "hello";
    record.time = std::chrono::sys_days{std::chrono::year{2026} / 1 / 2} + std::chrono::hours(3) +
                  std::chrono::milliseconds(45);
    CHECK(nf::format_record(record) == "03:00:00.045Z  INFO [ray] hello");
}

TEST_CASE("Logging from several threads loses nothing") {
    nf::Logger logger;
    const auto sink = std::make_shared<nf::MemorySink>(10000);
    logger.add_sink(sink);
    {
        std::vector<std::jthread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&logger] {
                for (int i = 0; i < 1000; ++i) {
                    logger.write(nf::LogLevel::Info, "test", "message");
                }
            });
        }
    }
    CHECK(sink->snapshot().size() == 4000);
}

TEST_CASE("FileSink writes a file and reports failure to open one") {
    const auto directory = std::filesystem::temp_directory_path();
    // A Devanagari name, because user folders are not always ASCII.
    const auto path = directory / u8"nexforge_\u092A\u0930\u0940\u0915\u094D\u0937\u0923.log";
    {
        auto sink = nf::FileSink::create(path);
        REQUIRE(sink.ok());
        nf::Logger logger;
        logger.add_sink(sink.value());
        logger.write(nf::LogLevel::Info, "test", "to disk");
    }
    std::ifstream file(path);
    std::stringstream text;
    text << file.rdbuf();
    CHECK(text.str().find("[test] to disk\n") != std::string::npos);
    file.close();
    std::filesystem::remove(path);

    const auto missing = nf::FileSink::create(directory / "no_such_folder" / u8"\u0915.log");
    REQUIRE_FALSE(missing.ok());
    CHECK(missing.error().code == nf::ErrorCode::Io);
}
