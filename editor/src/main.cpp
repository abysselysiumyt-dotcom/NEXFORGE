// SPDX-License-Identifier: Apache-2.0
//
// NEXFORGE Studio.

#include "nexforge/core/file.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/editor/studio.hpp"
#include "nexforge/platform/system.hpp"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <optional>

namespace {

using namespace nf;
using Clock = std::chrono::steady_clock;

constexpr const char* usage = R"(Usage: nexforge_studio [options] [scene.nfscene | project folder]

  --gpu N             Use GPU number N (see nexforge_shapes --list-gpus)
  --validation MODE   off, on or required (default: on in debug builds)
  --capture FILE.png  Save a picture of the window after a few frames, then exit
  --help              Show this text
)";

struct Options {
    std::optional<std::uint32_t> gpu;
    std::optional<std::filesystem::path> capture;
    std::optional<std::filesystem::path> scene;
#ifdef NDEBUG
    ray::Validation validation = ray::Validation::Off;
#else
    ray::Validation validation = ray::Validation::IfAvailable;
#endif
    bool help = false;
};

Result<Options> parse_options(const std::vector<std::string>& arguments) {
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& name = arguments[i];
        const std::string value = i + 1 < arguments.size() ? arguments[i + 1] : "";
        if (name == "--help") {
            options.help = true;
        } else if (name == "--gpu") {
            std::uint32_t index = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), index);
            if (value.empty() || parsed.ptr != value.data() + value.size()) {
                return make_error(ErrorCode::InvalidArgument, "--gpu needs a number");
            }
            options.gpu = index;
            ++i;
        } else if (name == "--validation" &&
                   (value == "off" || value == "on" || value == "required")) {
            options.validation = value == "off"  ? ray::Validation::Off
                                 : value == "on" ? ray::Validation::IfAvailable
                                                 : ray::Validation::Required;
            ++i;
        } else if (name == "--capture" && !value.empty()) {
            options.capture = path_from_utf8(value);
            ++i;
        } else if (!name.starts_with("-") && !options.scene) {
            options.scene = path_from_utf8(name);
        } else {
            return make_error(ErrorCode::InvalidArgument, "Invalid option {}. Try --help", name);
        }
    }
    return options;
}

Status run(const Options& options, const std::shared_ptr<MemorySink>& console,
           const std::filesystem::path& settings) {
    auto platform = platform::Platform::create();
    if (!platform) {
        return platform.error();
    }
    auto window = platform.value()->create_window({"NEXFORGE Studio", {1440, 860}, true});
    if (!window) {
        return window.error();
    }
    ray::RendererDesc renderer_desc;
    renderer_desc.application_name = "NEXFORGE Studio";
    renderer_desc.surface = window.value().get();
    renderer_desc.validation = options.validation;
    renderer_desc.gpu_index = options.gpu;
    auto renderer = ray::Renderer::create(renderer_desc);
    if (!renderer) {
        return renderer.error();
    }

    editor::StudioDesc studio_desc;
    studio_desc.renderer = renderer.value().get();
    studio_desc.window = window.value().get();
    studio_desc.log = console;
    // Pictures for documentation should always show the standard layout.
    if (!settings.empty() && !options.capture) {
        studio_desc.layout_file = settings / "studio-layout-2.ini";
        studio_desc.settings_folder = settings;
    }
    studio_desc.start_screen = !options.scene;
    studio_desc.scale = window.value()->content_scale();
    auto studio = editor::Studio::create(studio_desc);
    if (!studio) {
        return studio.error();
    }
    if (options.scene) {
        // A damaged file is shown in the console. The editor still starts.
        if (const auto opened = studio.value()->open(*options.scene); !opened) {
            log::error("studio", opened.error());
        }
    }

    std::string title;
    auto last_frame = Clock::now();
    int quiet_frames = 0;
    for (int frame = 0; !studio.value()->should_close(); ++frame) {
        // Draw a few more frames after the last event, for animations and layout, and
        // then only ten per second, so that an idle editor leaves the computer alone.
        if (quiet_frames > 5 && !studio.value()->animating()) {
            platform.value()->wait_events(std::chrono::milliseconds(100));
        } else {
            platform.value()->poll_events();
        }
        const auto events = window.value()->take_events();
        quiet_frames = events.empty() ? quiet_frames + 1 : 0;
        for (const auto& event : events) {
            studio.value()->on_event(event);
        }

        const auto size = window.value()->framebuffer_size();
        if (size.width == 0 || size.height == 0) {
            platform.value()->wait_events(std::chrono::milliseconds(100)); // Minimised.
            continue;
        }
        const auto now = Clock::now();
        const float seconds = std::chrono::duration<float>(now - last_frame).count();
        last_frame = now;
        const auto input = studio.value()->frame({size.width, size.height}, seconds);
        if (!input) {
            return input.error();
        }
        if (std::string new_title = studio.value()->title(); new_title != title) {
            title = std::move(new_title);
            window.value()->set_title(title);
        }

        if (options.capture && frame == 5) {
            const auto image = renderer.value()->render_and_capture(input.value());
            if (!image) {
                return image.error();
            }
            if (!image.value()) {
                return make_error(ErrorCode::Graphics, "There was no frame to capture");
            }
            return write_png(*options.capture, *image.value());
        }
        if (const auto outcome = renderer.value()->render(input.value()); !outcome) {
            return outcome.error();
        }
    }
    return {};
}

} // namespace

int main(int argc, char** argv) {
    default_logger().add_sink(std::make_shared<ConsoleSink>());
    const auto console = std::make_shared<MemorySink>(2000);
    default_logger().add_sink(console);

    const auto options = parse_options(platform::command_line(argc, argv));
    if (!options) {
        platform::show_fatal_error("NEXFORGE Studio", options.error().message);
        return 2;
    }
    if (options.value().help) {
        std::fputs(usage, stdout);
        return 0;
    }

    std::filesystem::path settings;
    if (const auto directory = platform::settings_directory()) {
        settings = directory.value();
        if (auto file = FileSink::create(settings / "studio.log")) {
            default_logger().add_sink(file.value());
        } else {
            log::warning("studio", "{}", file.error().message);
        }
    } else {
        log::warning("studio", "Settings are not kept: {}", directory.error().message);
    }
    log::info("studio", "NEXFORGE Studio {}", std::string_view(NEXFORGE_VERSION));

    const auto status = run(options.value(), console, settings);
    if (!status) {
        log::error("studio", status.error());
        default_logger().flush();
        platform::show_fatal_error("NEXFORGE Studio cannot continue", status.error().message);
        return 1;
    }
    return 0;
}
