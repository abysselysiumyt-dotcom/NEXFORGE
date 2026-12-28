// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/project/project.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using namespace nf;
using project::Project;
namespace fs = std::filesystem;

namespace {

/// A folder that is removed again after the test.
struct TemporaryFolder {
    fs::path path =
        fs::temp_directory_path() / u8"nexforge_\u092A\u0930\u093F\u092F\u094B\u091C\u0928\u093E";
    TemporaryFolder() {
        fs::remove_all(path);
        fs::create_directory(path);
    }
    ~TemporaryFolder() { fs::remove_all(path); }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
};

} // namespace

TEST_CASE("A project can be created, saved, moved and opened") {
    const TemporaryFolder temporary;
    const fs::path folder = temporary.path / u8"\u0916\u0947\u0932 One";
    const std::string name = "\xE0\xA4\x96\xE0\xA5\x87\xE0\xA4\xB2 \"One\"";
    {
        auto created = Project::create(folder, name);
        REQUIRE(created.ok());
        CHECK(fs::is_directory(folder / "scenes"));
        CHECK(fs::is_directory(folder / "assets"));
        REQUIRE(created.value().set_start_scene("scenes/a/level 1.nfscene").ok());
        REQUIRE(created.value().save().ok());
    }
    const fs::path moved = temporary.path / "moved";
    fs::rename(folder, moved);
    for (const fs::path& path : {moved, moved / "project.nexforge"}) {
        const auto opened = Project::open(path);
        REQUIRE(opened.ok());
        CHECK(opened.value().name() == name);
        CHECK(opened.value().folder() == moved);
        CHECK(opened.value().start_scene() == "scenes/a/level 1.nfscene");
        CHECK(opened.value().resolve(opened.value().start_scene()).value() ==
              (moved / "scenes" / "a" / "level 1.nfscene"));
    }
    // An existing project must not be overwritten.
    CHECK_FALSE(Project::create(moved, "Other").ok());
    CHECK(Project::open(moved).value().name() == name);
}

TEST_CASE("Paths inside a project work both ways and cannot lead outside") {
    const TemporaryFolder temporary;
    const auto project = Project::create(temporary.path / "game", "Game").value();
    const fs::path file = project.folder() / "assets" / u8"\u0930\u0902\u0917" / "x.png";
    const auto inner = project.inner_path(file);
    REQUIRE(inner.has_value());
    CHECK(*inner == "assets/\xE0\xA4\xB0\xE0\xA4\x82\xE0\xA4\x97/x.png");
    CHECK(project.resolve(*inner).value() == file);

    CHECK_FALSE(project.inner_path(temporary.path / "secret.txt").has_value());
    CHECK_FALSE(project.inner_path(temporary.path / "game2" / "a").has_value());
    for (const char* bad : {"", "/etc/passwd", "../secret", "a/../../b", "a//b", "a/", "C:/x",
                            "a\\..\\b", "\\\\server\\x", ".", "a/./b", "nul", "scenes/CON.txt"}) {
        CAPTURE(bad);
        CHECK_FALSE(project.resolve(bad).ok());
    }
}

TEST_CASE("The project of a file is found in the folders above") {
    const TemporaryFolder temporary;
    const auto project = Project::create(temporary.path / "game", "Game").value();
    fs::create_directories(project.folder() / "scenes" / "deep" / "er");
    CHECK(Project::find_folder(project.folder() / "scenes" / "deep" / "er" / "x.nfscene") ==
          project.folder());
    CHECK_FALSE(Project::find_folder(temporary.path / "x.nfscene").has_value());
}

TEST_CASE("Damaged project files give errors that say what is wrong") {
    const TemporaryFolder temporary;
    const fs::path file = temporary.path / "project.nexforge";
    const auto error_of = [&](const std::string& text) {
        REQUIRE(write_file_atomic(file, text).ok());
        const auto opened = Project::open(temporary.path);
        return opened.ok() ? std::string("no error") : opened.error().message;
    };
    const auto contains = [](const std::string& text, const char* part) {
        return text.find(part) != std::string::npos;
    };
    const std::string start = R"({"format": "nexforge-project", "version": 1, "name": "A")";
    CHECK(error_of(start + R"(, "start_scene": "scenes/a.nfscene"})") == "no error");
    CHECK(contains(error_of("{\n oops"), "line 2"));
    CHECK(contains(error_of("[]"), "not a NEXFORGE project"));
    CHECK(contains(error_of(R"({"format": "nexforge-project", "version": 9})"), "newer"));
    CHECK(contains(error_of(start + "}"), "start_scene"));
    CHECK(contains(error_of(start + R"(, "start_scene": "../../x"})"), "inside a project"));
    CHECK(contains(error_of(start + R"(, "start_scene": "a", "nme": 1})"), "nme"));
    const std::string good = start + R"(, "start_scene": "scenes/a.nfscene"})";
    for (std::size_t size = 0; size < good.size(); ++size) {
        CHECK(error_of(good.substr(0, size)) != "no error");
    }
    fs::remove(file);
    CHECK(Project::open(temporary.path).error().code == ErrorCode::NotFound);
}

TEST_CASE("Names are checked for every system") {
    for (const char* good : {"Level 1", ".hidden", "a.b.c", "console", "COM10",
                             "\xE0\xA4\x96\xE0\xA5\x87\xE0\xA4\xB2"}) {
        CAPTURE(good);
        CHECK_FALSE(project::file_name_problem(good).has_value());
    }
    for (const char* bad : {"", "..", "a/b", "a?", "x.", "x ", " x", "com1", "Aux.txt", "a\nb"}) {
        CAPTURE(bad);
        CHECK(project::file_name_problem(bad).has_value());
    }
}
