// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "../support/gltf_builder.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/editor/settings.hpp"
#include "nexforge/editor/studio.hpp"
#include "nexforge/material/material_file.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene/skin.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <string>

using namespace nf;
using platform::Key;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

/// Runs the whole editor without a window and feeds it input.
struct Session {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    std::shared_ptr<MemorySink> log = std::make_shared<MemorySink>(100);
    std::unique_ptr<editor::Studio> studio;
    ray::Extent extent{1280, 800};

    explicit Session(editor::StudioDesc desc = {}) {
        default_logger().add_sink(log);
        desc.renderer = renderer.get();
        desc.log = log;
        auto created = editor::Studio::create(desc);
        studio = std::move(created).value();
        frames(4);
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { default_logger().remove_sink(log); }

    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            const auto input = studio->frame(extent, 1.0F / 60.0F);
            REQUIRE(input.ok());
            const auto outcome = renderer->render(input.value());
            if (!outcome) {
                FAIL(outcome.error().describe());
            }
        }
    }

    /// Presses the keys in order and releases them, all between two frames, as happens
    /// when somebody types quickly.
    void press(std::initializer_list<Key> keys) { press_with_frames(keys, 0); }
    /// Leaves time for a frame after every single event.
    void press_slowly(std::initializer_list<Key> keys) { press_with_frames(keys, 1); }

    void press_with_frames(std::initializer_list<Key> keys, int frames_between) {
        for (const Key key : keys) {
            studio->on_event(platform::KeyPressed{key, false});
            frames(frames_between);
        }
        for (const Key key : keys) {
            studio->on_event(platform::KeyReleased{key});
            frames(frames_between);
        }
        frames(8);
    }

    void type(const std::string& text) {
        for (const char c : text) {
            studio->on_event(platform::TextEntered{static_cast<unsigned char>(c)});
        }
        frames(3);
    }

    [[nodiscard]] editor::Document& document() { return studio->document(); }
    /// Without the sky and the four things below it.
    [[nodiscard]] std::size_t entity_count() { return document().scene().size() - 5; }
};

editor::StudioDesc with_layout(const std::filesystem::path& file) {
    editor::StudioDesc desc;
    desc.layout_file = file;
    return desc;
}

/// A folder that is removed again after the test.
struct TemporaryFolder {
    std::filesystem::path path;
    explicit TemporaryFolder(const char* name)
        : path(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove_all(path);
        std::filesystem::create_directory(path);
    }
    ~TemporaryFolder() { std::filesystem::remove_all(path); }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
};

} // namespace

TEST_CASE("Studio starts, draws all panels, and Vulkan has no complaints") {
    Session session;
    session.extent = {900, 600}; // As after resizing the window.
    session.frames(3);
    const auto input = session.studio->frame(session.extent, 0.016F);
    REQUIRE(input.ok());
    CHECK(input.value().offscreen_views.size() == 1);
    const auto image = session.renderer->render_and_capture(input.value());
    REQUIRE(image.ok());
    // The default scene has an orange cube in the middle of the viewport.
    std::size_t orange = 0;
    for (std::size_t i = 0; i < image.value()->pixels.size(); i += 4) {
        const auto* p = &image.value()->pixels[i];
        orange += p[0] > 150 && p[1] > 60 && p[1] < 170 && p[2] < 90 ? 1U : 0U;
    }
    CHECK(orange > 1000);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Keyboard shortcuts create, delete, undo and redo") {
    Session session;
    REQUIRE(session.document().create("Extra", std::nullopt).ok());
    CHECK(session.entity_count() == 3);
    session.press({Key::LeftControl, Key::D});
    CHECK(session.entity_count() == 4);
    session.press({Key::Delete});
    CHECK(session.entity_count() == 3);
    session.press({Key::LeftControl, Key::Z});
    CHECK(session.entity_count() == 4);
    session.press({Key::RightControl, Key::Z});
    session.press({Key::LeftControl, Key::Z});
    CHECK(session.entity_count() == 2);
    session.press({Key::LeftControl, Key::Y});
    CHECK(session.entity_count() == 3);
    session.press({Key::LeftControl, Key::LeftShift, Key::Z});
    CHECK(session.entity_count() == 4);
}

TEST_CASE("Shortcuts work at any typing speed") {
    Session session;
    session.press_slowly({Key::LeftControl, Key::N}); // Nothing changed, so no question.
    REQUIRE(session.document().create("Extra", std::nullopt).ok());
    session.press_slowly({Key::LeftControl, Key::Z});
    CHECK(session.entity_count() == 2);
    session.press_slowly({Key::LeftControl, Key::Y});
    CHECK(session.entity_count() == 3);
    session.press_slowly({Key::LeftControl, Key::LeftShift, Key::Z});
    session.press_slowly({Key::LeftControl, Key::D});
    CHECK(session.entity_count() == 4);
}

TEST_CASE("Shortcuts are not lost when events share a frame in awkward ways") {
    // Each digit is the number of events that arrive before the next frame.
    for (const char* pattern : {"4", "13", "121", "112", "1111", "22", "31", "211"}) {
        CAPTURE(pattern);
        Session session;
        REQUIRE(session.document().create("Extra", std::nullopt).ok());
        const std::array<platform::Event, 4> events{
            platform::KeyPressed{Key::LeftControl, false}, platform::KeyPressed{Key::Z, false},
            platform::KeyReleased{Key::LeftControl}, platform::KeyReleased{Key::Z}};
        std::size_t next = 0;
        for (const char* p = pattern; *p != '\0'; ++p) {
            for (int i = 0; i < *p - '0'; ++i) {
                session.studio->on_event(events[next++]);
            }
            session.frames(1);
        }
        session.frames(6);
        CHECK(session.entity_count() == 2);
    }
}

TEST_CASE("Typing a new name does not trigger shortcuts") {
    Session session;
    const auto id = session.document().create("Old", std::nullopt).value();
    session.press({Key::F2});
    session.type("Fred");
    session.press({Key::Delete}); // Belongs to the text field.
    session.press({Key::Enter});
    const auto& scene = session.document().scene();
    REQUIRE(scene.find(id) != scene::Entity{});
    CHECK(scene.name(scene.find(id)) == "Fred");
    session.press({Key::LeftControl, Key::Z});
    CHECK(scene.name(scene.find(id)) == "Old");
}

TEST_CASE("Closing asks about unsaved changes") {
    Session clean;
    clean.studio->on_event(platform::CloseRequested{});
    CHECK(clean.studio->should_close());

    Session changed;
    REQUIRE(changed.document().create("Extra", std::nullopt).ok());
    changed.studio->on_event(platform::CloseRequested{});
    changed.frames(3);
    CHECK_FALSE(changed.studio->should_close());
    // Shortcuts must not work behind the dialog.
    changed.press({Key::LeftControl, Key::Z});
    CHECK(changed.entity_count() == 3);
    changed.press({Key::Escape});
    CHECK_FALSE(changed.studio->should_close());
    changed.press({Key::LeftControl, Key::Z});
    CHECK(changed.entity_count() == 2);
    changed.studio->on_event(platform::CloseRequested{});
    CHECK(changed.studio->should_close());
}

TEST_CASE("Ctrl+S saves to the file that was opened") {
    const auto path = std::filesystem::temp_directory_path() / "nexforge_studio_test.nfscene";
    {
        editor::Document document;
        REQUIRE(document.save(path).ok());
    }
    Session session;
    REQUIRE(session.studio->open(path).ok());
    CHECK(session.studio->title() == "nexforge_studio_test.nfscene - NEXFORGE Studio");
    REQUIRE(session.document().create("Extra", std::nullopt).ok());
    CHECK(session.studio->title() == "nexforge_studio_test.nfscene* - NEXFORGE Studio");
    session.press({Key::LeftControl, Key::S});
    CHECK_FALSE(session.document().has_unsaved_changes());
    CHECK(editor::Document::open(path).value().scene().size() == 8);
    std::filesystem::remove(path);
    // A file that cannot be opened leaves everything as it is.
    CHECK_FALSE(session.studio->open(path).ok());
    CHECK(session.entity_count() == 3);
}

TEST_CASE("The file dialogs work with the keyboard alone") {
    const auto folder = std::filesystem::temp_directory_path() / "nexforge_dialog_test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directory(folder);
    const auto size_of = [&](const char* name) {
        return editor::Document::open(folder / name).value().scene().size() - 5; // Without the sky.
    };
    Session session;
    REQUIRE(session.document().save(folder / "a.nfscene").ok());
    REQUIRE(session.document().create("Extra", std::nullopt).ok());

    // The dialog suggests the present name. Escape must change nothing.
    session.press({Key::LeftControl, Key::LeftShift, Key::S});
    session.press({Key::Enter}); // Asks whether to replace the file.
    session.press({Key::Escape});
    CHECK(size_of("a.nfscene") == 2);
    CHECK(session.document().has_unsaved_changes());

    session.press({Key::LeftControl, Key::LeftShift, Key::S});
    session.press({Key::Enter});
    CHECK(size_of("a.nfscene") == 2); // Not before the question was answered.
    session.press({Key::Enter});
    CHECK(size_of("a.nfscene") == 3);
    CHECK_FALSE(session.document().has_unsaved_changes());

    session.press({Key::LeftControl, Key::LeftShift, Key::S});
    session.type("b");
    session.press({Key::Enter});
    CHECK(size_of("b.nfscene") == 3);
    CHECK(session.document().path() == folder / "b.nfscene");

    REQUIRE(session.document().create("Another", std::nullopt).ok());
    session.press({Key::LeftControl, Key::S});
    CHECK(size_of("b.nfscene") == 4);
    session.press({Key::LeftControl, Key::O});
    session.type("missing");
    session.press({Key::Enter});
    CHECK(session.entity_count() == 4);
    session.press({Key::Escape});
    session.press({Key::LeftControl, Key::O});
    session.type("a");
    session.press({Key::Enter});
    CHECK(session.document().path() == folder / "a.nfscene");
    CHECK(session.entity_count() == 3);
    std::filesystem::remove_all(folder);
}

TEST_CASE("Saving from the question goes on with what was asked for") {
    const auto path = std::filesystem::temp_directory_path() / "nexforge_question_test.nfscene";
    Session session;
    REQUIRE(session.document().save(path).ok());
    REQUIRE(session.document().create("Extra", std::nullopt).ok());
    session.studio->on_event(platform::CloseRequested{});
    session.frames(3);
    session.press({Key::Enter}); // "Save" is the default.
    CHECK(session.studio->should_close());
    CHECK(editor::Document::open(path).value().scene().size() == 8);
    std::filesystem::remove(path);
}

TEST_CASE("Objects are selected and moved with the mouse in the viewport") {
    Session session;
    const auto move = [&](float x, float y) {
        session.studio->on_event(platform::MouseMoved{x, y});
        session.frames(1);
    };
    const auto button = [&](bool pressed) {
        session.studio->on_event(
            platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
        session.frames(1);
    };
    // Find the cube by its colour, since the layout decides where it is.
    const auto input = session.studio->frame(session.extent, 0.016F);
    const auto image = session.renderer->render_and_capture(input.value());
    Vec2 sum{};
    float count = 0;
    // Below the toolbar, whose active buttons are orange too.
    for (std::uint32_t y = 120; y < 480; ++y) {
        for (std::uint32_t x = 240; x < 880; ++x) { // Only the viewport.
            const auto p = image.value()->at(x, y);
            if (p[0] > 90 && p[0] > p[2] + 60) {
                sum = {sum.x + static_cast<float>(x), sum.y + static_cast<float>(y)};
                count += 1;
            }
        }
    }
    REQUIRE(count > 100);
    const Vec2 cube{sum.x / count, sum.y / count};

    move(cube.x, cube.y);
    button(true);
    button(false);
    const auto id = session.document().selection();
    REQUIRE(id.valid());
    const auto& scene = session.document().scene();
    CHECK(scene.name(scene.find(id)) == "Cube");
    CHECK_FALSE(session.document().can_undo()); // Selecting is not a change.

    // The green handle for Y goes straight up from the centre of the cube.
    const auto height = [&] { return scene.local(scene.find(id)).position.y; };
    const auto drag_up = [&] {
        move(cube.x, cube.y - 60);
        button(true);
        for (float up = 70; up <= 120; up += 10) {
            move(cube.x, cube.y - up);
        }
    };
    drag_up();
    button(false);
    CHECK(height() > 0.7F);
    CHECK(session.document().undo_label() == "Move Cube");
    session.press({Key::LeftControl, Key::Z});
    CHECK(height() == 0.5F);
    CHECK_FALSE(session.document().can_undo());

    // Escape in the middle of a drag takes it back, and moving on does nothing.
    drag_up();
    CHECK(height() > 0.7F);
    session.press({Key::Escape});
    CHECK(height() == 0.5F);
    move(cube.x, cube.y - 200);
    CHECK(height() == 0.5F);
    button(false);
    CHECK_FALSE(session.document().can_undo());
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("The panel layout is kept, and a damaged layout file does no harm") {
    const auto path = std::filesystem::temp_directory_path() / "nexforge_studio_layout.ini";
    std::filesystem::remove(path);
    { const Session session(with_layout(path)); }
    CHECK(std::filesystem::file_size(path) > 100);
    { const Session session(with_layout(path)); }
    std::filesystem::resize_file(path, 300);
    { const Session session(with_layout(path)); }
    std::filesystem::remove(path);
}

TEST_CASE("WASD moves the camera, but not while typing or with Ctrl") {
    Session session;
    const auto eye = [&] {
        const auto input = session.studio->frame(session.extent, 0.0F);
        return *input.value().offscreen_views[0].grid_eye;
    };
    const auto key = [&](Key k, bool down) {
        if (down) {
            session.studio->on_event(platform::KeyPressed{k, false});
        } else {
            session.studio->on_event(platform::KeyReleased{k});
        }
    };
    const auto hold = [&](Key k, int frames, float seconds) {
        const Vec3 before = eye();
        key(k, true);
        for (int i = 0; i < frames; ++i) {
            REQUIRE(session.studio->frame(session.extent, seconds).ok());
        }
        CHECK(session.studio->animating() == (k != Key::LeftControl));
        key(k, false);
        const Vec3 after = eye();
        CHECK(length(eye() - after) == 0.0F); // Stops at once.
        CHECK_FALSE(session.studio->animating());
        return after - before;
    };
    const Vec3 forward = hold(Key::W, 30, 1.0F / 60.0F);
    CHECK(length(forward) > 1.0F);
    CHECK(forward.y < 0.0F); // The camera looks down, and flies where it looks.
    const Vec3 backward = hold(Key::S, 30, 1.0F / 60.0F);
    CHECK(length(forward + backward) < 0.01F);
    const Vec3 right = hold(Key::D, 30, 1.0F / 60.0F);
    CHECK(right.y == doctest::Approx(0.0));
    CHECK(std::abs(dot(right, forward)) < 0.01F);
    CHECK(dot(right, cross(forward, Vec3{0.0F, 1.0F, 0.0F})) > 0.0F); // Not to the left.
    CHECK(length(right + hold(Key::A, 30, 1.0F / 60.0F)) < 0.01F);
    CHECK(hold(Key::E, 10, 1.0F / 60.0F).y > 0.5F);
    CHECK(hold(Key::Q, 10, 1.0F / 60.0F).y < -0.5F);
    // Slow computers fly just as fast.
    CHECK(length(hold(Key::W, 15, 1.0F / 30.0F)) == doctest::Approx(length(forward)).epsilon(0.1));

    key(Key::LeftShift, true);
    REQUIRE(session.studio->frame(session.extent, 0.0F).ok());
    const Vec3 fast = hold(Key::S, 15, 1.0F / 60.0F);
    key(Key::LeftShift, false);
    REQUIRE(session.studio->frame(session.extent, 0.0F).ok());
    CHECK(length(fast) == doctest::Approx(2.0F * length(forward)).epsilon(0.1));

    REQUIRE(session.document().create("Extra", std::nullopt).ok());
    const Vec3 before = eye();
    session.press({Key::LeftControl, Key::D});
    CHECK(length(eye() - before) == 0.0F);
    session.press({Key::F2});
    key(Key::W, true);
    session.type("wasd");
    key(Key::W, false);
    CHECK(length(eye() - before) == 0.0F);
    session.press({Key::Enter});
    CHECK_FALSE(session.document().undo_label() == "Duplicate Extra");
}

TEST_CASE("A project opens with its start scene and is remembered") {
    const TemporaryFolder temporary("nexforge_studio_project");
    const auto folder = temporary.path / "Game";
    {
        const auto project = project::Project::create(folder, "My Game").value();
        editor::Document document;
        REQUIRE(document.create("Hero", std::nullopt).ok());
        REQUIRE(document.save(folder / "scenes" / "main.nfscene").ok());
        REQUIRE(document.create("Second", std::nullopt).ok());
        REQUIRE(document.save(folder / "scenes" / "other.nfscene").ok());
    }
    editor::StudioDesc desc;
    desc.settings_folder = temporary.path / "settings";
    std::filesystem::create_directory(desc.settings_folder);
    desc.start_screen = true;
    {
        Session session(desc);
        CHECK(session.studio->title() == "NEXFORGE Studio");
        CHECK(session.studio->frame(session.extent, 0.016F).value().offscreen_views.empty());
        session.press({Key::W}); // Must do no harm here.
        REQUIRE(session.studio->open(folder / "project.nexforge").ok());
        session.frames(3);
        CHECK(session.studio->title() == "main.nfscene - My Game - NEXFORGE Studio");
        CHECK(session.entity_count() == 3);
        CHECK(session.studio->project()->folder() == folder);
        check_no_validation_messages(*session.renderer);
    }
    const auto settings = editor::Settings::load(desc.settings_folder / "settings.json");
    REQUIRE(settings.value().recent_projects.size() == 1);
    CHECK(settings.value().recent_projects[0] == folder);
    {
        // Opening a scene from outside brings its project along.
        Session session(desc);
        REQUIRE(session.studio->open(folder / "scenes" / "other.nfscene").ok());
        session.frames(3);
        CHECK(session.entity_count() == 4);
        REQUIRE(session.studio->project() != nullptr);
        CHECK(session.studio->project()->name() == "My Game");
    }
    {
        // Without its start scene, the project is still usable.
        std::filesystem::remove(folder / "scenes" / "main.nfscene");
        Session session(desc);
        REQUIRE(session.studio->open(folder).ok());
        session.frames(3);
        CHECK(session.studio->title() == "Untitled - My Game - NEXFORGE Studio");
        CHECK_FALSE(session.studio->open(temporary.path / "settings").ok());
        CHECK(session.studio->project() != nullptr);
    }
}

TEST_CASE("Unsaved changes are offered again after a crash") {
    const TemporaryFolder temporary("nexforge_studio_recovery");
    const auto file = temporary.path / "scene.nfscene";
    editor::StudioDesc desc;
    desc.settings_folder = temporary.path;
    desc.recovery_interval = 0.05F;
    const auto copies = [&] {
        std::error_code error;
        std::size_t count = 0;
        for (std::filesystem::directory_iterator it(temporary.path / "recovery", error), end;
             !error && it != end; it.increment(error)) {
            count += it->path().extension() == ".nfscene" ? 1U : 0U;
        }
        return count;
    };
    {
        Session session(desc);
        REQUIRE(session.document().save(file).ok());
        session.frames(10);
        CHECK(copies() == 0);
        REQUIRE(session.document().create("Precious", std::nullopt).ok());
        session.frames(10);
        CHECK(copies() == 1);
        session.press({Key::LeftControl, Key::S});
        CHECK(copies() == 0); // Saved, so there is nothing to protect.
        REQUIRE(session.document().create("Lost", std::nullopt).ok());
        session.frames(10);
        // Ends without being closed.
    }
    CHECK(copies() == 1);
    {
        Session session(desc);
        session.press({Key::LeftControl, Key::D}); // Shortcuts wait for the answer.
        session.press({Key::Enter});               // Recover.
        CHECK(session.entity_count() == 4);
        CHECK(session.document().path() == file);
        CHECK(session.document().has_unsaved_changes());
        CHECK(copies() == 1);
        session.press({Key::LeftControl, Key::S});
        CHECK(copies() == 0);
        CHECK(editor::Document::open(file).value().scene().size() == 9);
        session.studio->on_event(platform::CloseRequested{});
        CHECK(session.studio->should_close());
    }
    CHECK(copies() == 0);
}

TEST_CASE("A model is dragged from the Files panel into the scene") {
    const TemporaryFolder temporary("nexforge_studio_model");
    const auto folder = temporary.path / "Game";
    REQUIRE(project::Project::create(folder, "Game").ok());
    REQUIRE(editor::Document().save(folder / "scenes" / "main.nfscene").ok());
    // At the top of the project, where the panel begins.
    REQUIRE(write_file_atomic(folder / "a sign.glb", test::square_glb()).ok());
    REQUIRE(write_file_atomic(folder / "broken.glb", "not a model").ok());
    Session session;
    REQUIRE(session.studio->open(folder).ok());
    session.frames(3);
    const auto move = [&](Vec2 to) {
        session.studio->on_event(platform::MouseMoved{to.x, to.y});
        session.frames(1);
    };
    const auto button = [&](bool pressed) {
        session.studio->on_event(
            platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
        session.frames(1);
    };
    // The panels are where the default layout puts them.
    bool dropped = false;
    for (float x = 60.0F; x < 900.0F && !dropped; x += 60.0F) {
        move({x, 650.0F});
        button(true);
        move({x + 10.0F, 615.0F});
        move({560.0F, 420.0F});
        move({561.0F, 421.0F});
        button(false);
        session.frames(2);
        dropped = session.entity_count() == 3;
    }
    REQUIRE(dropped);
    const auto& scene = session.document().scene();
    const auto entity = scene.find(session.document().selection());
    CHECK(scene.name(entity) == "a sign");
    REQUIRE(scene.components(entity).model.has_value());
    CHECK(session.document().undo_label() == "Create a sign");

    // Renaming the file does not break the scene, also after opening it again.
    session.press({Key::LeftControl, Key::S});
    std::filesystem::rename(folder / "a sign.glb", folder / "assets" / "shield.glb");
    session.frames(150);
    CHECK(session.renderer->stats().textures > 0);
    const auto draws = [&] {
        return session.studio->frame(session.extent, 0.0F).value().offscreen_views[0].draws.size();
    };
    CHECK(draws() == 3);
    REQUIRE(session.studio->open(folder).ok());
    CHECK(draws() == 3);
    session.press({Key::LeftControl, Key::Z}); // There is nothing to undo any more.
    CHECK(session.entity_count() == 3);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Play drops things, and Stop gives back exactly the scene from before") {
    Session session;
    auto& document = session.document();
    const auto cube = [&] {
        scene::EntityId id;
        document.scene().visit([&](scene::Entity e, const Mat4&) {
            if (document.scene().name(e) == "Cube") {
                id = document.scene().id(e);
            }
        });
        return id;
    }();
    REQUIRE(document.set_transform(cube, {{0.0F, 3.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());
    const std::string before = scene::scene_to_text(document.scene()).value();
    const auto height = [&] {
        const scene::Scene& shown = session.studio->shown_scene();
        return shown.local(shown.find(cube)).position.y;
    };
    const auto draw_height = [&] {
        // What Ray gets, which is what the user sees.
        const auto input = session.studio->frame(session.extent, 0.0F);
        float top = -1.0F;
        for (const ray::DrawItem& item : input.value().offscreen_views[0].draws) {
            top = std::max(top, item.transform.at(1, 3));
        }
        return top;
    };
    CHECK_FALSE(session.studio->animating());

    session.press({Key::F5});
    CHECK(session.studio->playing());
    CHECK(session.studio->animating());
    session.frames(30);
    CHECK(height() < 2.5F);
    CHECK(draw_height() == height());

    session.press({Key::F6}); // Pause.
    const float paused = height();
    CHECK_FALSE(session.studio->animating());
    session.frames(10);
    CHECK(height() == paused);
    session.press({Key::F7}); // One step.
    CHECK(height() < paused);
    session.press({Key::F6});
    session.frames(120);
    CHECK(height() == doctest::Approx(0.5F).epsilon(0.02));

    // Nothing may change the document meanwhile, but the camera works.
    // Look after every single one, since the last would undo the others.
    const auto unchanged = [&] {
        return document.undo_label() == "Move Cube" &&
               scene::scene_to_text(document.scene()).value() == before;
    };
    session.press({Key::Delete});
    CHECK(unchanged());
    session.press({Key::LeftControl, Key::D});
    CHECK(unchanged());
    session.press({Key::LeftControl, Key::Z});
    CHECK(unchanged());
    session.studio->on_event(platform::MouseMoved{1050.0F, 142.0F}); // The hierarchy.
    session.frames(1);
    session.studio->on_event(platform::MouseButtonChanged{platform::MouseButton::Right, true});
    session.frames(1);
    session.studio->on_event(platform::MouseButtonChanged{platform::MouseButton::Right, false});
    session.frames(2);
    CHECK(unchanged());
    const auto camera = [&] {
        return session.studio->frame(session.extent, 0.0F).value().offscreen_views[0].grid_eye;
    };
    const auto eye = camera();
    session.studio->on_event(platform::KeyPressed{Key::W, false});
    session.frames(5);
    session.studio->on_event(platform::KeyReleased{Key::W});
    CHECK(length(*camera() - *eye) > 0.1F);

    session.press({Key::F5});
    CHECK_FALSE(session.studio->playing());
    CHECK(scene::scene_to_text(document.scene()).value() == before);
    CHECK(height() == 3.0F);
    session.press({Key::LeftControl, Key::Z}); // Undo works as before.
    CHECK(height() == 0.5F);

    // Opening another scene stops playing.
    session.press({Key::F5});
    session.press({Key::LeftControl, Key::N});
    session.frames(2);
    CHECK_FALSE(session.studio->playing());
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Keys are set, previewed, moved and deleted in the timeline") {
    Session session;
    auto& document = session.document();
    scene::EntityId cube;
    document.scene().visit([&](scene::Entity e, const Mat4&) {
        cube = document.scene().name(e) == "Cube" ? document.scene().id(e) : cube;
    });
    const auto times = [&] {
        const auto& animation = document.scene().components(document.scene().find(cube)).animation;
        return animation ? animation->times(scene::Channel::Position) : std::vector<float>();
    };
    const auto x_of_cube = [&] {
        const scene::Scene& shown = session.studio->shown_scene();
        return shown.local(shown.find(cube)).position.x;
    };
    const auto move = [&](float x, float y) {
        session.studio->on_event(platform::MouseMoved{x, y});
        session.frames(1);
    };
    const auto button = [&](bool pressed) {
        session.studio->on_event(
            platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
        session.frames(1);
    };
    move(652.0F, 18.0F); // The tab for animation, with its larger timeline.
    button(true);
    button(false);
    session.frames(3);
    session.press({Key::K}); // Nothing is selected, so nothing happens.
    CHECK_FALSE(document.can_undo());
    document.select(cube);
    session.press({Key::K});
    CHECK(times() == std::vector{0.0F});

    // The ruler, wherever the layout has put it: dragging in it moves the playhead.
    float ruler = 0.0F;
    for (float y = 590.0F; y < 680.0F && ruler == 0.0F; y += 4.0F) {
        move(600.0F, y);
        button(true);
        button(false);
        ruler = document.time() > 0.0F ? y : 0.0F;
    }
    REQUIRE(ruler > 0.0F);
    const float time = document.time();
    CHECK(std::abs(time * 20.0F - std::round(time * 20.0F)) < 1e-3F); // On the grid.
    REQUIRE(document.set_transform(cube, {{4.0F, 0.5F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());
    session.frames(1);
    CHECK(times() == std::vector{0.0F, time});

    // Preview.
    document.set_time(0.0F);
    session.press({Key::Space});
    CHECK(session.studio->animating());
    session.frames(30);
    CHECK(x_of_cube() > 0.0F);
    CHECK(document.time() > 0.4F);
    session.press({Key::Space});
    CHECK_FALSE(session.studio->animating());

    // Find the second key and drag it to the right.
    bool dragged = false;
    float row = 0.0F;
    for (float y = ruler + 14.0F; y < ruler + 50.0F && !dragged; y += 6.0F) {
        move(600.0F, y);
        button(true);
        move(620.0F, y);
        move(660.0F, y);
        button(false);
        dragged = times().size() == 2 && times()[1] > time + 0.1F;
        row = y;
    }
    REQUIRE(dragged);
    CHECK(document.undo_label() == "Move keys");
    session.press({Key::LeftControl, Key::Z});
    CHECK(times() == std::vector{0.0F, time}); // One step, however long the drag.
    session.press({Key::LeftControl, Key::Y});

    // Delete means the selected keys here, and not the cube.
    session.press({Key::Delete});
    CHECK(session.entity_count() == 2);
    CHECK(times().size() == 2); // Undo has cleared the selection of keys.
    move(660.0F, row);
    button(true);
    button(false);
    session.press({Key::Delete});
    CHECK(times() == std::vector{0.0F});
    CHECK(session.entity_count() == 2);

    // While playing, the timeline only shows.
    const std::string before = scene::scene_to_text(document.scene_to_save()).value();
    const float playhead = document.time();
    session.press({Key::F5});
    session.press({Key::K});
    move(700.0F, ruler);
    button(true);
    button(false);
    CHECK(scene::scene_to_text(document.scene_to_save()).value() == before);
    CHECK(document.time() == playhead);
    session.press({Key::F5});
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Every part of the interface can be drawn at every size of text") {
    for (const float scale : {1.0F, 1.5F, 2.5F}) {
        editor::StudioDesc desc;
        desc.scale = scale;
        Session session(desc);
        session.studio->document().select(
            session.document().scene().id(session.document().scene().children({})[1]));
        session.press({Key::K});
        for (const ray::Extent extent :
             {ray::Extent{1920, 1080}, ray::Extent{640, 400}, ray::Extent{60, 40}}) {
            session.extent = extent;
            session.frames(4);
        }
        check_no_validation_messages(*session.renderer);
    }
}

TEST_CASE("The quality of the picture is used, remembered, and lowered on slow computers") {
    const TemporaryFolder folder("nexforge_quality_test");
    using Quality = editor::PictureQuality;
    const auto lines = [](Session& session) {
        // Lines of the grid are twice as wide in a picture of twice the size.
        const auto input = session.studio->frame(session.extent, 1.0F / 60.0F);
        REQUIRE(input.ok());
        REQUIRE(input.value().offscreen_views.size() == 1);
        return input.value().offscreen_views[0].grid_line_width;
    };
    editor::Settings settings;
    settings.quality = Quality::Best;
    REQUIRE(settings.save(folder.path / "settings.json").ok());
    CHECK(editor::Settings::load(folder.path / "settings.json").value().quality == Quality::Best);
    editor::StudioDesc desc;
    desc.settings_folder = folder.path;
    {
        Session best(desc);
        CHECK(lines(best) == 2.0F);
        check_no_validation_messages(*best.renderer);
    }
    const auto play_slowly = [](Session& session, float seconds) {
        session.press({Key::F5});
        for (int i = 0; i < 25; ++i) {
            const auto input = session.studio->frame(session.extent, seconds);
            REQUIRE(input.ok());
            REQUIRE(session.renderer->render(input.value()).ok());
        }
        session.press({Key::F5});
    };
    {
        Session chosen(desc);
        play_slowly(chosen, 0.12F); // 8 frames per second, but the user wants it.
        CHECK(lines(chosen) == 2.0F);
    }
    std::filesystem::remove(folder.path / "settings.json");
    desc.quality = Quality::Best;
    {
        Session fast_enough(desc);
        play_slowly(fast_enough, 1.0F / 60.0F);
        CHECK(lines(fast_enough) == 2.0F);
    }
    {
        Session slow(desc);
        play_slowly(slow, 0.12F);
        CHECK(lines(slow) == 1.0F);
        check_no_validation_messages(*slow.renderer);
    }
    // That was not a choice of the user, so the next start may try again.
    CHECK_FALSE(editor::Settings::load(folder.path / "settings.json").value().quality.has_value());
}

TEST_CASE("Turning the camera only counts what the mouse moves after the click") {
    Session session;
    const auto camera = [&] {
        const auto input = session.studio->frame(session.extent, 1.0F / 60.0F);
        REQUIRE(input.ok());
        return input.value().offscreen_views[0].view_projection;
    };
    session.studio->on_event(platform::MouseMoved{560.0F, 180.0F});
    session.frames(3);
    const Mat4 before = camera();
    // All of this in one frame, as on a slow computer.
    session.studio->on_event(platform::MouseMoved{560.0F, 320.0F});
    session.studio->on_event(platform::MouseButtonChanged{platform::MouseButton::Right, true});
    session.frames(4);
    CHECK(camera() == before);
    session.studio->on_event(platform::MouseMoved{620.0F, 320.0F});
    session.frames(2);
    CHECK_FALSE(camera() == before);
    session.studio->on_event(platform::MouseButtonChanged{platform::MouseButton::Right, false});
}

TEST_CASE("A shape can be modeled with the keys of Blender") {
    Session session;
    const auto cube = [&] {
        scene::EntityId id;
        const scene::Scene& scene = session.document().scene();
        scene.visit(
            [&](scene::Entity e, const Mat4&) { id = scene.name(e) == "Cube" ? scene.id(e) : id; });
        return id;
    }();
    const auto mesh = [&]() -> const geometry::PolyMesh* {
        const auto& shape = session.document().scene().shape(session.document().scene().find(cube));
        return shape && shape->mesh ? shape->mesh.get() : nullptr;
    };
    session.document().select(cube);
    session.press({Key::Tab});
    session.press({Key::A});
    session.press({Key::LeftAlt, Key::A});
    session.press({Key::E}); // Nothing is selected, so nothing happens.
    CHECK(mesh() == nullptr);
    CHECK(session.entity_count() == 2);
    session.press({Key::A});
    session.press({Key::Digit2});
    session.press({Key::LeftControl, Key::B});
    session.type("0.1");
    session.press({Key::Enter});
    REQUIRE(mesh() != nullptr);
    CHECK(mesh()->faces.size() == 26);
    // Keys that mean something else outside do not get through.
    session.press({Key::Digit3});
    session.press({Key::S});
    session.type("2");
    session.press({Key::Escape});
    CHECK(mesh()->faces.size() == 26);
    session.press({Key::A});
    session.press({Key::Delete}); // Everything is selected, and that would leave nothing.
    CHECK(session.entity_count() == 2);
    CHECK(mesh()->faces.size() == 26);
    session.press({Key::LeftControl, Key::Z});
    CHECK(mesh() == nullptr);
    session.press({Key::LeftControl, Key::Y});
    CHECK(mesh() != nullptr);
    session.press({Key::Tab});
    session.press({Key::Delete}); // Outside, this is about the object.
    CHECK(session.entity_count() == 1);
    session.press({Key::LeftControl, Key::Z});
    // Playing ends modeling.
    session.document().select(cube);
    session.press({Key::Tab});
    session.press({Key::F5});
    session.frames(10);
    session.press({Key::F5});
    session.press({Key::Delete});
    CHECK(session.entity_count() == 1);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("The speed test tries all qualities, and leaves everything as it was") {
    const TemporaryFolder folder("nexforge_speed_test");
    editor::StudioDesc desc;
    desc.settings_folder = folder.path;
    desc.quality = editor::PictureQuality::Smooth;
    Session session(desc);
    CHECK_FALSE(session.studio->animating());
    const auto view = [&] {
        const auto input = session.studio->frame(session.extent, 0.25F);
        REQUIRE(input.ok());
        REQUIRE(input.value().offscreen_views.size() == 1);
        REQUIRE(session.renderer->render(input.value()).ok());
        return input.value().offscreen_views[0].view_projection;
    };
    const Mat4 before = view();
    session.press({Key::F8});
    CHECK(session.studio->animating()); // The panel shows what is measured now.

    const auto click = [&] {
        session.studio->on_event(platform::MouseMoved{60.0F, 657.0F}); // The button.
        session.frames(2);
        for (const bool pressed : {true, false}) {
            session.studio->on_event(
                platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
            session.frames(1);
        }
    };
    const auto said = [&](const char* text) {
        const auto records = session.log->snapshot();
        return std::ranges::any_of(records, [&](const LogRecord& record) {
            return record.message.find(text) != std::string::npos;
        });
    };
    click();
    int frames = 0;
    bool turned = false;
    while (!said("The speed test is done") && frames < 200) {
        turned |= view() != before;
        ++frames;
    }
    CHECK(turned);
    CHECK(frames >= 58); // Three times five seconds.
    CHECK(frames < 70);
    CHECK(said("Fast ("));
    CHECK(said("Smooth ("));
    CHECK(said("Best (4K) ("));
    CHECK(view() == before);
    // It was not the user who chose a quality.
    const auto settings = editor::Settings::load(folder.path / "settings.json");
    REQUIRE(settings.ok());
    CHECK_FALSE(settings.value().quality.has_value());
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Tabs show other panels, and an effect is added, runs and is undone") {
    const TemporaryFolder folder("nexforge_tabs");
    Session session(with_layout(folder.path / "layout.ini"));
    const auto click = [&](float x, float y) {
        session.studio->on_event(platform::MouseMoved{x, y});
        session.frames(2);
        for (const bool pressed : {true, false}) {
            session.studio->on_event(
                platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
            session.frames(1);
        }
        session.frames(3);
    };
    const auto view = [&] {
        const auto input = session.studio->frame(session.extent, 0.1F);
        REQUIRE(input.ok());
        REQUIRE(!input.value().offscreen_views.empty());
        return input.value().offscreen_views[0]; // The others are pictures of effects.
    };
    const Mat4 before = view().view_projection;
    CHECK(view().grid_eye.has_value());
    click(823.0F, 18.0F); // Game: a wider picture without the grid.
    CHECK_FALSE(view().grid_eye.has_value());
    CHECK(view().view_projection != before);
    click(290.0F, 18.0F); // Scene.
    CHECK(view().grid_eye.has_value());
    CHECK(view().view_projection == before);

    // The panel that was in front is there again. The one for speed keeps pictures coming.
    session.press({Key::F8});
    CHECK(session.studio->animating());
    click(743.0F, 18.0F);
    session.frames(8);
    CHECK_FALSE(session.studio->animating());
    click(290.0F, 18.0F);
    CHECK(session.studio->animating());
    click(40.0F, 597.0F); // The tab of the project.
    CHECK_FALSE(session.studio->animating());
    click(743.0F, 18.0F);
    session.frames(8); // The pictures of the templates are drawn.
    click(290.0F, 18.0F);
    CHECK_FALSE(session.studio->animating());

    const std::size_t entities = session.entity_count();
    click(743.0F, 18.0F);     // Effects.
    session.press({Key::F8}); // Goes to where that panel is.
    CHECK(session.studio->animating());
    click(743.0F, 18.0F);
    session.frames(8);
    CHECK_FALSE(session.studio->animating());
    const auto window = session.studio->frame(session.extent, 0.1F);
    REQUIRE(window.ok());
    const auto image = session.renderer->render_and_capture(window.value());
    REQUIRE(image.ok());
    int glowing = 0; // The picture of the fire.
    for (std::uint32_t y = 640; y < 725; ++y) {
        for (std::uint32_t x = 16; x < 116; ++x) {
            const auto p = image.value()->at(x, y);
            glowing += p[0] > 180 && p[0] > p[2] + 60 ? 1 : 0;
        }
    }
    CHECK(glowing > 40);
    click(56.0F, 690.0F); // Fire.
    CHECK(session.entity_count() == entities + 5);
    CHECK(session.document().undo_label() == "Create Fire");
    CHECK(session.studio->animating());
    REQUIRE(view().particles.size() == 3);
    const double time = view().particles[0].time;
    session.frames(6);
    CHECK(view().particles[0].time > time + 0.09);
    session.studio->on_event(platform::MouseMoved{560.0F, 300.0F}); // Or its picture moves.
    session.press({Key::LeftControl, Key::Z});
    CHECK(session.entity_count() == entities);
    CHECK(view().particles.empty());
    CHECK_FALSE(session.studio->animating());

    // With a shape selected, the tab for modeling starts right away.
    session.document().scene().visit([&](scene::Entity e, const Mat4&) {
        if (session.document().scene().name(e) == "Cube") {
            session.document().select(session.document().scene().id(e));
        }
    });
    click(372.0F, 18.0F);
    session.press({Key::A});
    session.press({Key::G}); // Moves the points of the shape.
    session.type("1");
    session.press({Key::Enter});
    CHECK(session.document().can_undo());
    CHECK(session.entity_count() == entities);
    CHECK(std::filesystem::exists(folder.path / "layout-effects-3.ini"));
    check_no_validation_messages(*session.renderer);
}

namespace {

/// Moves and clicks with time for the interface in between.
struct Mouse {
    Session& session;

    void move(Vec2 to) {
        session.studio->on_event(platform::MouseMoved{to.x, to.y});
        session.frames(2);
    }
    void button(bool pressed, platform::MouseButton which = platform::MouseButton::Left) {
        session.studio->on_event(platform::MouseButtonChanged{which, pressed});
        session.frames(1);
    }
    void click(float x, float y, platform::MouseButton which = platform::MouseButton::Left) {
        move({x, y});
        button(true, which);
        button(false, which);
        session.frames(4);
    }
    void twice(float x, float y) {
        move({x, y});
        for (int i = 0; i < 2; ++i) {
            button(true);
            button(false);
        }
        session.frames(4);
    }
    void drag(Vec2 from, Vec2 to) {
        move(from);
        button(true);
        move({from.x + 9.0F, from.y});
        move({(from.x + to.x) * 0.5F, (from.y + to.y) * 0.5F});
        move(to);
        move({to.x + 1.0F, to.y});
        button(false);
        session.frames(4);
    }
};

const scene::ParticlesComponent& first_emitter(const scene::Scene& scene) {
    return *scene.components(scene::emitters_in(scene, scene.children({}).front()).front())
                .particles;
}

} // namespace

TEST_CASE("An effect is a file that is edited in its tab, and scenes follow it") {
    const TemporaryFolder folder("nexforge_own_effect");
    REQUIRE(project::Project::create(folder.path / "Game", "Game").ok());
    REQUIRE(editor::Document().save(folder.path / "Game" / "scenes" / "main.nfscene").ok());
    Session session;
    REQUIRE(session.studio->open(folder.path / "Game").ok());
    Mouse mouse{session};
    const std::size_t entities = session.document().scene().size();
    mouse.click(743.0F, 18.0F); // Effects.
    mouse.click(60.0F, 597.0F); // New effect.
    const auto file = folder.path / "Game" / "effects" / "New effect.nfeffect";
    REQUIRE(std::filesystem::exists(file));
    REQUIRE(&session.studio->edited_document() != &session.document());
    CHECK(session.document().scene().size() == entities);
    CHECK(session.studio->animating());

    // Everything stays below one entity, which cannot be deleted.
    editor::Document& effect = session.studio->edited_document();
    const scene::EntityId root = effect.scene().id(effect.scene().children({}).front());
    CHECK_FALSE(effect.destroy(root).ok());
    CHECK(effect.scene().children({}).size() == 1);
    const std::size_t parts = effect.scene().size();
    effect.create_effect(scene::Effect::Fireworks, {0.0F, 1.0F, 0.0F});
    CHECK(effect.scene().children({}).size() == 1);
    session.press({Key::LeftControl, Key::Z}); // The keys mean the effect now.
    CHECK(effect.scene().size() == parts);
    CHECK(session.document().scene().size() == entities);

    // It is saved by itself after a moment.
    const auto emitter = scene::emitters_in(effect.scene(), effect.scene().find(root)).front();
    scene::Components components = effect.scene().components(emitter);
    components.particles->find(scene::ModuleType::SpawnRate)->inputs[0].value = {123, 123, 123};
    REQUIRE(effect.set_components(effect.scene().id(emitter), components).ok());
    session.frames(60);
    const auto saved = scene::load_scene(file);
    REQUIRE(saved.ok());
    CHECK(first_emitter(saved.value()).number(scene::ModuleType::SpawnRate, 0) == 123.0F);

    // Back in the scene, it is added as a reference.
    mouse.click(290.0F, 18.0F);
    REQUIRE(&session.studio->edited_document() == &session.document());
    const float tile = std::filesystem::exists(folder.path / "Game" / "assets") ? 370.0F : 260.0F;
    mouse.twice(tile, 690.0F); // The folder "effects", which comes after "assets".
    session.frames(8);
    mouse.drag({260.0F, 690.0F}, {500.0F, 400.0F});
    const scene::Scene& scene = session.document().scene();
    REQUIRE(scene.size() == entities + 1);
    const scene::Entity used = scene.find(session.document().selection());
    CHECK(scene.name(used) == "New effect");
    REQUIRE(scene.components(used).effect.has_value());
    const auto particles = [&] {
        const auto input = session.studio->frame(session.extent, 0.1F);
        REQUIRE(input.ok());
        return input.value().offscreen_views[0].particles.size();
    };
    CHECK(particles() == 1);

    // What changes in the file changes in the scene.
    scene::Scene changed = saved.value();
    const auto lamp = changed.create("Second", changed.children({}).front());
    scene::Components more;
    more.particles.emplace();
    REQUIRE(changed.set_components(lamp, more).ok());
    REQUIRE(scene::save_scene(changed, file).ok());
    session.frames(150);
    CHECK(particles() == 2);

    // A damaged file is a message, and nothing else.
    REQUIRE(write_file_atomic(file, "{").ok());
    session.frames(150);
    CHECK(particles() == 0);
    CHECK(scene.size() == entities + 1);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Modules are switched off, chosen and added with the mouse") {
    Session session;
    Mouse mouse{session};
    const scene::EntityId fire =
        session.document().create_effect(scene::Effect::Sparks, {0.0F, 1.0F, 0.0F});
    const scene::Scene& scene = session.document().scene();
    const auto emitter = scene::emitters_in(scene, scene.find(fire)).front();
    session.document().select(scene.id(emitter));
    mouse.click(743.0F, 18.0F); // Effects.
    session.frames(6);
    const auto modules = [&] { return scene.components(emitter).particles->modules; };
    const auto before = modules();

    // The emitter is the first card of the system, and its modules are rows in it. Which row is
    // where depends on the size of the text, so this looks for it.
    std::optional<float> row;
    for (float y = 250.0F; y < 420.0F && !row; y += 6.0F) {
        mouse.click(503.0F, y);
        if (modules() != before) {
            row = y;
        }
    }
    REQUIRE(row);
    const auto now = modules();
    REQUIRE(now.size() == before.size());
    int off = 0;
    for (std::size_t i = 0; i < now.size(); ++i) {
        off += now[i].enabled != before[i].enabled ? 1 : 0;
    }
    CHECK(off == 1);
    session.press({Key::LeftControl, Key::Z});
    CHECK(modules() == before);

    // Every button of every group opens its menu without harm.
    for (float y = 230.0F; y < 700.0F; y += 23.0F) {
        mouse.click(688.0F, y);
        session.press({Key::Escape});
    }
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Files of a project are made, named, copied, moved and deleted") {
    const TemporaryFolder temporary("nexforge_files_panel");
    const auto folder = temporary.path / "Game";
    REQUIRE(project::Project::create(folder, "Game").ok());
    REQUIRE(editor::Document().save(folder / "scenes" / "main.nfscene").ok());
    Session session;
    REQUIRE(session.studio->open(folder).ok());
    session.frames(3);
    Mouse mouse{session};
    const auto exists = [&](const char* name) { return std::filesystem::exists(folder / name); };

    // The button "New" and the first line of its menu. The name can be typed right away.
    mouse.click(44.0F, 631.0F);
    mouse.click(90.0F, 655.0F);
    session.type("Looks");
    session.press({Key::Enter});
    REQUIRE(exists("Looks"));
    CHECK_FALSE(exists("New folder"));

    // A right click between the files has the same menu.
    mouse.click(600.0F, 765.0F, platform::MouseButton::Right);
    session.frames(3);
    session.press({Key::Escape});

    mouse.click(44.0F, 631.0F);
    mouse.click(90.0F, 685.0F); // Material.
    session.type("Rock");
    session.press({Key::Enter});
    REQUIRE(exists("Rock.nfmaterial"));

    // It is selected, so the keys mean it and not the scene.
    session.press({Key::LeftControl, Key::D});
    CHECK(exists("Rock 2.nfmaterial"));
    session.press({Key::F2});
    session.type("Stone");
    session.press({Key::Enter});
    REQUIRE(exists("Stone.nfmaterial"));
    CHECK_FALSE(exists("Rock 2.nfmaterial"));
    session.press({Key::F2});
    session.type("Nonsense");
    session.press({Key::Escape}); // Keeps the old name.
    CHECK(exists("Stone.nfmaterial"));
    session.press({Key::Delete});
    CHECK(exists("Stone.nfmaterial")); // Not without asking.
    session.press({Key::Enter});
    CHECK_FALSE(exists("Stone.nfmaterial"));
    CHECK(exists(".trash/Stone.nfmaterial"));
    CHECK(session.entity_count() == 2);

    // The start scene and the open one are not deleted, but moving them is fine.
    REQUIRE(std::filesystem::exists(session.document().path()));
    bool opened = false;
    for (float x = 260.0F; x < 900.0F && !opened; x += 40.0F) {
        mouse.click(x, 690.0F);
        session.press({Key::F2});
        session.type("Levels");
        session.press({Key::Enter});
        opened = exists("Levels/main.nfscene");
        if (!opened && exists("Levels")) { // Another folder. Its name goes back.
            std::filesystem::rename(folder / "Levels", folder / ("Other " + std::to_string(x)));
            session.frames(70);
        } else if (!opened && exists("Levels.nfmaterial")) {
            std::filesystem::rename(folder / "Levels.nfmaterial",
                                    folder / ("Else " + std::to_string(x) + ".nfmaterial"));
            session.frames(70);
        }
    }
    REQUIRE(opened);
    CHECK(session.document().path() == folder / "Levels" / "main.nfscene");
    REQUIRE(session.studio->project() != nullptr);
    CHECK(session.studio->project()->start_scene() == "Levels/main.nfscene");
    session.press({Key::Delete});
    session.press({Key::Enter});
    CHECK(exists("Levels/main.nfscene"));
    REQUIRE(session.studio->open(folder).ok());
    CHECK(session.entity_count() == 2);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("A material is made from a template, changed, and used on an object") {
    const TemporaryFolder folder("nexforge_material_tab");
    REQUIRE(project::Project::create(folder.path / "Game", "Game").ok());
    Session session;
    session.extent = {1440, 860};
    REQUIRE(session.studio->open(folder.path / "Game").ok());
    const auto click = [&](float x, float y) {
        session.studio->on_event(platform::MouseMoved{x, y});
        session.frames(2);
        for (const bool pressed : {true, false}) {
            session.studio->on_event(
                platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
            session.frames(1);
        }
        session.frames(4);
    };
    scene::Components components;
    components.shape.emplace();
    const auto cube = session.document().create("Thing", components);
    REQUIRE(cube.ok());
    const std::size_t entities = session.document().scene().size();
    const auto material = [&] {
        const scene::Scene& scene = session.document().scene();
        return scene.components(scene.find(cube.value())).shape->material;
    };
    session.document().select(cube.value());

    click(555.0F, 18.0F); // Materials.
    session.frames(8);
    click(572.0F, 150.0F); // Bricks.
    const auto file = folder.path / "Game" / "materials" / "Bricks.nfmaterial";
    REQUIRE(std::filesystem::exists(file));
    const auto nodes = [&] { return material::load_material(file).value().nodes().size(); };
    const std::size_t all = nodes();
    CHECK(all > 5);
    session.frames(8);
    CHECK_FALSE(session.studio->animating()); // It rests, although it shows a preview.
    click(900.0F, 79.0F);                     // Use on selected object.
    REQUIRE(material().has_value());

    // The blend mode is chosen from a list, and the arrow hides what is not connected.
    click(240.0F, 578.0F);
    click(180.0F, 640.0F);
    click(1382.0F, 268.0F);
    session.frames(40);
    CHECK(material::load_material(file).value().settings.blend == material::Blend::Masked);
    CHECK(material::load_material(file).value().output().collapsed);
    session.press({Key::LeftControl, Key::Z});
    session.press({Key::LeftControl, Key::Z});
    session.frames(40);
    CHECK(material::load_material(file).value().settings == material::Settings{});
    CHECK_FALSE(material::load_material(file).value().output().collapsed);

    // Keys change the material and not the scene, and it saves itself.
    session.press({Key::LeftControl, Key::A});
    session.press({Key::Delete});
    CHECK(session.studio->animating());
    session.frames(40);
    CHECK_FALSE(session.studio->animating());
    CHECK(nodes() == 1);
    CHECK(session.document().scene().size() == entities);
    session.press({Key::LeftControl, Key::Z});
    session.frames(40);
    CHECK(nodes() == all);
    CHECK(material().has_value());

    // The preview gets another texture while the interface still shows the old one.
    session.extent = {1100, 700};
    session.frames(4);

    // The scene shows it, and so does the inspector.
    click(290.0F, 18.0F);
    session.frames(8);
    CHECK_FALSE(session.studio->animating());
    session.press({Key::LeftControl, Key::Z});
    CHECK_FALSE(material().has_value());
    session.press({Key::LeftControl, Key::Y});
    REQUIRE(material().has_value());

    // Somebody else deletes the file.
    click(555.0F, 18.0F);
    std::filesystem::remove(file);
    session.frames(130);
    click(290.0F, 18.0F);
    session.frames(4);
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("A cube gets bones, bends and is painted, all with the mouse") {
    Session session;
    session.extent = {1440, 860};
    const auto at = [&](float x, float y) {
        session.studio->on_event(platform::MouseMoved{x, y});
        session.frames(2);
    };
    const auto button = [&](bool pressed) {
        session.studio->on_event(
            platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
        session.frames(2);
    };
    const auto click = [&](float x, float y) {
        at(x, y);
        button(true);
        button(false);
        session.frames(4);
    };
    const scene::Scene& scene = session.document().scene();
    const scene::Entity cube = scene.children({})[1];
    session.document().select(scene.id(cube));
    click(463.0F, 18.0F); // Rigging.
    session.frames(4);
    click(75.0F, 245.0F); // Chain, with four bones.
    REQUIRE(scene::bones_below(scene, cube).size() == 4);
    for (int i = 0; i < 3; ++i) {
        click(134.0F, 425.0F); // More points.
    }
    CHECK(scene.shape(cube)->mesh->faces.size() == 6U * 64U);
    click(134.0F, 521.0F); // Bind.
    REQUIRE(scene.components(cube).skin);
    CHECK(scene.components(cube).skin->weights->size() == scene.shape(cube)->mesh->points.size());

    click(98.0F, 339.0F); // The second bone in the list.
    const scene::Entity bone = scene::bones_below(scene, cube)[1];
    CHECK(session.document().selection() == scene.id(bone));
    session.press({Key::K});
    REQUIRE(scene.components(bone).animation);
    session.press({Key::LeftControl, Key::Z});
    CHECK_FALSE(scene.components(bone).animation);

    click(210.0F, 105.0F); // Paint.
    session.document().select(scene.id(bone));
    session.frames(4);
    const scene::WeightsRef before = scene.components(cube).skin->weights;
    at(690.0F, 390.0F);
    button(true);
    at(700.0F, 440.0F);
    at(705.0F, 470.0F);
    button(false);
    const scene::WeightsRef after = scene.components(cube).skin->weights;
    CHECK_FALSE((after == before));
    CHECK(session.document().selection() == scene.id(bone)); // The bone stays selected.
    at(1000.0F, 600.0F);                                     // Beside the cube, nothing happens.
    button(true);
    button(false);
    CHECK((scene.components(cube).skin->weights == after));
    CHECK(session.document().selection() == scene.id(bone));
    session.press({Key::LeftControl, Key::Z}); // All of the stroke.
    CHECK((scene.components(cube).skin->weights == before));

    // It bends while it is modeled at rest, while playing, and in the other tabs.
    scene::Transform turned = scene.local(bone);
    turned.rotation = turned.rotation * axis_angle({1.0F, 0.0F, 0.0F}, 0.8F);
    REQUIRE(session.document().set_transform(scene.id(bone), turned).ok());
    for (const float tab : {372.0F, 652.0F, 290.0F}) {
        session.document().select(scene.id(cube));
        click(tab, 18.0F);
        session.frames(4);
    }
    session.press({Key::F5});
    session.frames(20);
    CHECK(session.studio->playing());
    session.press({Key::F5});
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("A sea is created, floats a cube while playing, and is undone") {
    Session session;
    const std::size_t entities = session.entity_count();
    session.document().create_water(scene::WaterKind::Sea, {0, 2, 0});
    const scene::Scene& scene = session.document().scene();
    CHECK(session.entity_count() == entities + 1);
    CHECK(session.document().undo_label() == "Create Sea");
    session.frames(3); // With its settings in the inspector.
    const auto view = [&] {
        const auto input = session.studio->frame(session.extent, 1.0F / 60.0F);
        REQUIRE(input.ok());
        return input.value().offscreen_views.front();
    };
    REQUIRE(view().waters.size() == 1);
    CHECK(view().waters[0].endless);
    CHECK(session.studio->animating());

    scene::EntityId cube;
    scene.visit([&](scene::Entity e, const Mat4&) {
        if (scene.name(e) == "Cube") {
            cube = scene.id(e);
        }
    });
    session.document().select(cube);
    session.frames(3); // Says whether it floats.
    CHECK(view().waters[0].ripples.empty());
    session.press({Key::F5});
    session.frames(40);
    CHECK_FALSE(view().waters[0].ripples.empty());
    session.press({Key::F5});
    CHECK(view().waters[0].ripples.empty());
    session.document().undo();
    CHECK(session.entity_count() == entities);
    CHECK(view().waters.empty());
    check_no_validation_messages(*session.renderer);
}

TEST_CASE("Every tab can be shown without a project") {
    Session session;
    for (const float x : {290.0F, 372.0F, 463.0F, 555.0F, 652.0F, 743.0F, 823.0F, 463.0F, 290.0F}) {
        session.studio->on_event(platform::MouseMoved{x, 18.0F});
        session.frames(2);
        for (const bool pressed : {true, false}) {
            session.studio->on_event(
                platform::MouseButtonChanged{platform::MouseButton::Left, pressed});
            session.frames(1);
        }
        session.frames(4);
        session.press({Key::LeftControl, Key::Z});
        session.press({Key::Delete});
    }
    check_no_validation_messages(*session.renderer);
}
