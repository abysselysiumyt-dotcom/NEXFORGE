// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/project/asset_library.hpp"

#include <doctest/doctest.h>

#include <filesystem>

using namespace nf;
using project::AssetLibrary;
namespace fs = std::filesystem;

namespace {

struct Folder {
    fs::path path = fs::temp_directory_path() / "nexforge_asset_test";
    Folder() {
        fs::remove_all(path);
        fs::create_directories(path / "assets");
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    ~Folder() { fs::remove_all(path); }

    fs::path add(const char* name, std::string_view contents) const {
        const fs::path file = path / "assets" / path_from_utf8(name);
        REQUIRE(write_file_atomic(file, contents).ok());
        return file;
    }
};

fs::path record_of(fs::path file) {
    file += ".nfasset";
    return file;
}

} // namespace

TEST_CASE("An asset keeps its ID when its file is moved, with or without its record") {
    const Folder folder;
    const fs::path rock = folder.add("rock.glb", "a rock");
    const fs::path tree = folder.add("tree.GLB", "a tree");
    AssetLibrary library(folder.path);
    CHECK_FALSE(fs::exists(record_of(rock))); // Only what is used gets one.
    const AssetId id = library.id_of(rock).value();
    const AssetId tree_id = library.id_of(tree).value();
    CHECK(id != tree_id);
    CHECK(library.id_of(rock).value() == id);
    CHECK(library.find(id) == rock);

    // Somebody moves only the model, and renames it.
    const fs::path stone = folder.path / "assets" / "nature" / "stone.glb";
    fs::create_directories(stone.parent_path());
    fs::rename(rock, stone);
    library.scan();
    CHECK(library.find(id) == stone);
    CHECK(fs::exists(record_of(stone)));
    CHECK_FALSE(fs::exists(record_of(rock)));

    // Somebody moves both, while NEXFORGE is not running.
    fs::rename(stone, rock);
    fs::rename(record_of(stone), record_of(rock));
    AssetLibrary again(folder.path);
    CHECK(again.find(id) == rock);
    CHECK(again.find(tree_id) == tree);

    // A changed model is still the same one, and is recognised by its new contents.
    REQUIRE(write_file_atomic(rock, "a better rock").ok());
    again.scan();
    fs::rename(rock, stone);
    again.scan();
    CHECK(again.find(id) == stone);

    fs::remove(stone);
    again.scan();
    CHECK_FALSE(again.find(id).has_value());
    REQUIRE(write_file_atomic(stone, "a better rock").ok()); // Restored from a backup.
    again.scan();
    CHECK(again.find(id) == stone);
}

TEST_CASE("Something with other contents does not take over a lost ID") {
    const Folder folder;
    const fs::path rock = folder.add("rock.glb", "a rock");
    AssetLibrary library(folder.path);
    const AssetId id = library.id_of(rock).value();
    fs::remove(rock);
    (void)folder.add("other.glb", "a fish"); // Of the same size.
    library.scan();
    CHECK_FALSE(library.find(id).has_value());
}

TEST_CASE("A copy of a model with its record becomes an asset of its own") {
    const Folder folder;
    const fs::path rock = folder.add("rock.glb", "a rock");
    AssetLibrary library(folder.path);
    const AssetId id = library.id_of(rock).value();
    // Its name sorts before the original.
    const fs::path copy = folder.path / "assets" / "another rock.glb";
    fs::copy_file(rock, copy);
    fs::copy_file(record_of(rock), record_of(copy));
    SUBCASE("found by a scan") { library.scan(); }
    SUBCASE("used right away") { CHECK(library.id_of(copy).value() != id); }
    CHECK(library.find(id) == rock);
    const AssetId copy_id = library.id_of(copy).value();
    CHECK(copy_id != id);
    CHECK(AssetLibrary(folder.path).find(copy_id) == copy);
}

TEST_CASE("Damaged records are left alone, and strange files do no harm") {
    const Folder folder;
    const fs::path rock = folder.add("rock.glb", "a rock");
    for (
        const char* text :
        {"", "{", "[]", "{}", "null", R"({"format":"nexforge-asset"})",
         R"({"format":"nexforge-asset","version":-1})",
         R"({"format":"nexforge-asset","version":99,"id":"1"})",
         R"({"format":"nexforge-asset","version":1,"id":"00000000000000000000000000000001","size":-4,"hash":"xyz"})"}) {
        REQUIRE(write_file_atomic(record_of(rock), text).ok());
        AssetLibrary library(folder.path);
        CHECK_FALSE(library.id_of(rock).ok());
        CHECK(read_file(record_of(rock), 1000).value() == text);
    }
    AssetLibrary library(folder.path);
    CHECK_FALSE(library.id_of(folder.path / "assets" / "missing.glb").ok());
    CHECK_FALSE(library.id_of(folder.path / ".." / "outside.glb").ok());
    CHECK_FALSE(library.find(AssetId{}).has_value());
}

TEST_CASE("Importing copies the file and never replaces one") {
    const Folder folder;
    const fs::path outside = fs::temp_directory_path() / path_from_utf8("nexforge_पेड़.glb");
    REQUIRE(write_file_atomic(outside, "a tree").ok());
    AssetLibrary library(folder.path);
    const auto first = library.import(outside);
    const auto second = library.import(outside);
    REQUIRE(first.ok());
    REQUIRE(second.ok());
    CHECK(first.value() != second.value());
    CHECK(display_path(second.value().filename()) == "nexforge_पेड़ 2.glb");
    CHECK(read_file(second.value(), 100).value() == "a tree");
    CHECK(library.id_of(first.value()).ok());
    fs::remove(outside);
}

TEST_CASE("Pictures are found and keep their IDs like models") {
    const Folder folder;
    const fs::path star = folder.add("star.PNG", "a star");
    (void)folder.add("notes.txt", "no picture");
    AssetLibrary library(folder.path);
    CHECK(library.pictures() == std::set<fs::path>{star});
    CHECK_FALSE(fs::exists(record_of(star)));
    const AssetId id = library.id_of(star).value();
    const fs::path moved = folder.path / "star 2.png";
    fs::rename(star, moved);
    library.scan();
    CHECK(library.pictures() == std::set<fs::path>{moved});
    CHECK(library.find(id) == moved);
}
