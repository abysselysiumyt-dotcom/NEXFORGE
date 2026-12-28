// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/editor/recovery.hpp"
#include "nexforge/editor/settings.hpp"

#include <doctest/doctest.h>

#include <filesystem>

using namespace nf;
using editor::Document;
using editor::Recovery;
using editor::Settings;
namespace fs = std::filesystem;

TEST_CASE("Unsaved changes survive a crash, and nothing else is offered") {
    const fs::path folder = fs::temp_directory_path() / u8"nexforge_\u092C\u091A\u093E\u0935";
    fs::remove_all(folder);
    const fs::path original = folder / u8"\u0926\u0943\u0936\u094D\u092F.nfscene";
    const fs::path copies = folder / "recovery";
    fs::create_directory(folder);
    bool first_is_running = true;
    const auto is_running = [&](std::uint32_t id) { return id == 1 && first_is_running; };

    Document document;
    REQUIRE(document.save(original).ok());
    Recovery first(copies, 1, is_running);
    Recovery second(copies, 2, is_running);
    CHECK(second.find().empty()); // The folder does not even exist.
    REQUIRE(first.update(document, folder).ok());
    CHECK(second.find().empty()); // Nothing is unsaved.

    REQUIRE(document.create("Precious", std::nullopt).ok());
    REQUIRE(first.update(document, folder).ok());
    CHECK(second.find().empty()); // The other Studio is still running.
    CHECK(first.find().empty());

    first_is_running = false; // It crashed.
    const auto found = second.find();
    REQUIRE(found.size() == 1);
    CHECK(found[0].original == original);
    CHECK(found[0].project == folder);
    auto recovered = Document::recover(found[0].copy, found[0].original);
    REQUIRE(recovered.ok());
    CHECK(recovered.value().scene().size() == 3);
    CHECK(recovered.value().path() == original);
    CHECK(recovered.value().has_unsaved_changes());
    CHECK_FALSE(recovered.value().can_undo());
    CHECK(Document::open(original).value().scene().size() == 2); // Untouched so far.

    // The copy is kept until the new Studio has its own, so a second crash is no problem.
    REQUIRE(second.update(recovered.value(), folder).ok());
    second.discard(found[0]);
    CHECK(second.find().empty());
    CHECK(fs::exists(copies / "2.nfscene"));
    REQUIRE(recovered.value().save(original).ok());
    REQUIRE(second.update(recovered.value(), folder).ok());
    CHECK(fs::is_empty(copies));
    CHECK_FALSE(recovered.value().has_unsaved_changes());
    fs::remove_all(folder);
}

TEST_CASE("A copy without details, or from the same process ID, can be recovered too") {
    const fs::path copies = fs::temp_directory_path() / "nexforge_recovery_test";
    fs::remove_all(copies);
    fs::create_directory(copies);
    Document document;
    REQUIRE(document.save(copies / "7.nfscene").ok());
    REQUIRE(write_file_atomic(copies / "notes.nfscene", "not ours").ok());
    REQUIRE(write_file_atomic(copies / "8.json", "{}").ok());
    Recovery recovery(copies, 7, [](std::uint32_t) { return false; });
    const auto found = recovery.find();
    REQUIRE(found.size() == 1);
    CHECK(found[0].original.empty());
    // The new copy has the same name as the old one, and must survive discarding that.
    REQUIRE(document.create("Extra", std::nullopt).ok());
    REQUIRE(recovery.update(document, {}).ok());
    recovery.discard(found[0]);
    CHECK(Document::open(copies / "7.nfscene").value().scene().size() == 3);
    fs::remove_all(copies);
}

TEST_CASE("Settings remember projects, the last one first") {
    const fs::path file = fs::temp_directory_path() / "nexforge_settings_test.json";
    fs::remove(file);
    CHECK(Settings::load(file).value().recent_projects.empty());
    Settings settings;
    for (int i = 0; i < 20; ++i) {
        settings.add_recent(fs::path("folder") / std::to_string(i));
    }
    settings.add_recent(fs::path(u8"\u0916\u0947\u0932"));
    settings.add_recent(fs::path("folder") / "15");
    CHECK(settings.recent_projects.size() == Settings::max_recent);
    CHECK(settings.recent_projects[0] == fs::path("folder") / "15");
    REQUIRE(settings.save(file).ok());
    CHECK(Settings::load(file).value().recent_projects == settings.recent_projects);

    for (const char* text :
         {"", "[1]", "{\"recent_projects\": 5}", "{\"recent_projects\": [1, {}]}"}) {
        REQUIRE(write_file_atomic(file, text).ok());
        const auto loaded = Settings::load(file);
        CHECK((!loaded.ok() || loaded.value().recent_projects.empty()));
    }
    fs::remove(file);
}
