// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/project/asset_library.hpp"
#include "nexforge/project/file_actions.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>

namespace fs = std::filesystem;
using namespace nf;

namespace {

struct Folder {
    fs::path path = fs::temp_directory_path() / "nexforge_file_actions";
    Folder() {
        fs::remove_all(path);
        fs::create_directories(path / "materials");
        fs::create_directories(path / "scenes");
    }
    ~Folder() { fs::remove_all(path); }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    void write(const char* name, std::string_view text) const {
        REQUIRE(write_file_atomic(path / name, text).ok());
    }
};

} // namespace

TEST_CASE("Files that are moved or renamed keep their ID") {
    const Folder folder;
    folder.write("materials/Rock.nfmaterial", "one");
    project::AssetLibrary library(folder.path);
    const AssetId id = library.id_of(folder.path / "materials/Rock.nfmaterial").value();

    const fs::path renamed = folder.path / "materials/Stone.nfmaterial";
    REQUIRE(project::move_file(folder.path / "materials/Rock.nfmaterial", renamed).ok());
    library.scan();
    CHECK(library.find(id) == renamed);

    // A whole folder as well.
    REQUIRE(project::move_file(folder.path / "materials", folder.path / "scenes/looks").ok());
    library.scan();
    CHECK(library.find(id) == folder.path / "scenes/looks/Stone.nfmaterial");

    // Nothing is replaced, and nothing disappears in itself.
    folder.write("other.nfmaterial", "two");
    CHECK_FALSE(project::move_file(folder.path / "other.nfmaterial",
                                   folder.path / "scenes/looks/Stone.nfmaterial")
                    .ok());
    CHECK_FALSE(project::move_file(folder.path / "scenes", folder.path / "scenes/looks/in").ok());
    CHECK_FALSE(project::move_file(folder.path / "missing", folder.path / "here").ok());
    CHECK(read_file(folder.path / "scenes/looks/Stone.nfmaterial", 100).value() == "one");
    CHECK(project::move_file(folder.path / "other.nfmaterial", folder.path / "other.nfmaterial")
              .ok());
}

TEST_CASE("Copies get names and IDs of their own") {
    const Folder folder;
    folder.write("materials/Rock.nfmaterial", "one");
    project::AssetLibrary library(folder.path);
    const AssetId id = library.id_of(folder.path / "materials/Rock.nfmaterial").value();

    const auto second = project::duplicate_file(folder.path / "materials/Rock.nfmaterial");
    REQUIRE(second.ok());
    CHECK(second.value() == folder.path / "materials/Rock 2.nfmaterial");
    const auto third = project::duplicate_file(second.value());
    REQUIRE(third.ok());
    CHECK(third.value() == folder.path / "materials/Rock 3.nfmaterial");
    library.scan();
    CHECK(library.find(id) == folder.path / "materials/Rock.nfmaterial");
    CHECK(library.id_of(second.value()).value() != id);

    const auto all = project::duplicate_file(folder.path / "materials");
    REQUIRE(all.ok());
    CHECK(all.value() == folder.path / "materials 2");
    CHECK(fs::exists(all.value() / "Rock.nfmaterial"));
    library.scan();
    CHECK(library.find(id) == folder.path / "materials/Rock.nfmaterial");
    CHECK(library.id_of(all.value() / "Rock.nfmaterial").value() != id);
    // A name that is only a number is a name.
    folder.write("7.nfmaterial", "x");
    CHECK(project::duplicate_file(folder.path / "7.nfmaterial").value() ==
          folder.path / "7 2.nfmaterial");
}

TEST_CASE("Who uses a file is known, and deleted files can be brought back") {
    const Folder folder;
    folder.write("materials/Rock.nfmaterial", "one");
    folder.write("materials/Unused.nfmaterial", "two");
    project::AssetLibrary library(folder.path);
    const fs::path rock = folder.path / "materials/Rock.nfmaterial";
    const fs::path unused = folder.path / "materials/Unused.nfmaterial";
    const AssetId id = library.id_of(rock).value();
    REQUIRE(library.id_of(unused).ok());
    folder.write("scenes/main.nfscene", "{\"material\": \"" + id.to_string() + "\"}");
    folder.write("scenes/empty.nfscene", "{}");

    const std::vector<fs::path> users{folder.path / "scenes/main.nfscene"};
    CHECK(project::users_of(folder.path, {rock}) == users);
    CHECK(project::users_of(folder.path, {folder.path / "materials"}) == users);
    CHECK(project::users_of(folder.path, {unused}).empty());
    // What is deleted along with it does not count.
    CHECK(project::users_of(folder.path, {rock, folder.path / "scenes"}).empty());

    const auto place = project::trash_file(folder.path, rock);
    REQUIRE(place.ok());
    library.scan();
    CHECK_FALSE(library.find(id).has_value());
    REQUIRE(project::move_file(place.value(), rock).ok());
    library.scan();
    CHECK(library.find(id) == rock);

    // Twice the same name is no problem there.
    REQUIRE(project::trash_file(folder.path, rock).ok());
    folder.write("materials/Rock.nfmaterial", "three");
    const auto again = project::trash_file(folder.path, rock);
    REQUIRE(again.ok());
    CHECK(again.value().filename() == "Rock 2.nfmaterial");
}
