// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/editor/studio.hpp"

#include <array>
#include <filesystem>
#include <initializer_list>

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

    explicit Session(const std::filesystem::path& layout = {}) {
        default_logger().add_sink(log);
        auto created = editor::Studio::create({renderer.get(), nullptr, log, layout, 1.0F});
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
    [[nodiscard]] std::size_t entity_count() { return document().scene().size(); }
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
    CHECK(editor::Document::open(path).value().scene().size() == 3);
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
        return editor::Document::open(folder / name).value().scene().size();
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
    CHECK(editor::Document::open(path).value().scene().size() == 3);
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
    // Below the toolbar, whose active button is orange too.
    for (std::uint32_t y = 120; y < session.extent.height; ++y) {
        for (std::uint32_t x = 0; x < session.extent.width; ++x) {
            const auto p = image.value()->at(x, y);
            if (p[0] > 150 && p[1] > 60 && p[1] < 170 && p[2] < 90) {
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
    { const Session session(path); }
    CHECK(std::filesystem::file_size(path) > 100);
    { const Session session(path); }
    std::filesystem::resize_file(path, 300);
    { const Session session(path); }
    std::filesystem::remove(path);
}
