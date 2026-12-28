// SPDX-License-Identifier: Apache-2.0
#include "example_app.hpp"

#include "nexforge/core/image.hpp"
#include "nexforge/core/log.hpp"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace nf::examples {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::string_view usage =
    R"(
Options:

  --list-gpus         List the GPUs in this machine and exit
  --gpu N             Use GPU number N from that list
  --size WxH          Window or image size (default 1280x720)
  --frames N          Exit after N frames
  --capture FILE.png  Save the last frame. Implies --frames 1 unless given
  --headless          Draw without opening a window (needs --frames or --capture)
  --no-vsync          Draw as fast as possible
  --validation MODE   off, on or required (default: on in debug builds)
  --verbose           Log more detail
  --help              Show this text

In the window: Escape closes it, F12 saves nexforge_screenshot.png.
)";

#ifdef NDEBUG
constexpr auto default_validation = ray::Validation::Off;
#else
constexpr auto default_validation = ray::Validation::IfAvailable;
#endif

struct Options {
    bool help = false;
    bool list_gpus = false;
    bool headless = false;
    bool vsync = true;
    bool verbose = false;
    std::optional<std::uint32_t> gpu;
    std::optional<std::uint32_t> frames;
    std::optional<std::filesystem::path> capture;
    std::optional<std::filesystem::path> file;
    ray::Extent size{1280, 720};
    ray::Validation validation = default_validation;
};

std::optional<std::uint32_t> parse_number(std::string_view text) {
    std::uint32_t value = 0;
    const char* end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, value);
    return error == std::errc{} && parsed_to == end ? std::optional(value) : std::nullopt;
}

std::optional<ray::Extent> parse_size(std::string_view text) {
    const auto separator = text.find('x');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }
    const auto width = parse_number(text.substr(0, separator));
    const auto height = parse_number(text.substr(separator + 1));
    if (!width || !height || *width == 0 || *height == 0) {
        return std::nullopt;
    }
    return ray::Extent{*width, *height};
}

Result<Options> parse_options(std::span<char*> arguments) {
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view name = arguments[i];
        const auto invalid = [&] {
            return make_error(ErrorCode::InvalidArgument,
                              "Invalid or missing value for {}. Try --help", name);
        };
        const auto next = [&]() -> std::string_view {
            return i + 1 < arguments.size() ? arguments[++i] : std::string_view{};
        };

        if (name == "--help") {
            options.help = true;
        } else if (name == "--list-gpus") {
            options.list_gpus = true;
        } else if (name == "--headless") {
            options.headless = true;
        } else if (name == "--no-vsync") {
            options.vsync = false;
        } else if (name == "--verbose") {
            options.verbose = true;
        } else if (name == "--gpu") {
            options.gpu = parse_number(next());
            if (!options.gpu) {
                return invalid();
            }
        } else if (name == "--frames") {
            options.frames = parse_number(next());
            if (!options.frames || *options.frames == 0) {
                return invalid();
            }
        } else if (name == "--size") {
            const auto size = parse_size(next());
            if (!size) {
                return invalid();
            }
            options.size = *size;
        } else if (name == "--capture") {
            const std::string_view path = next();
            if (path.empty()) {
                return invalid();
            }
            options.capture = path;
        } else if (name == "--validation") {
            const std::string_view mode = next();
            if (mode == "off") {
                options.validation = ray::Validation::Off;
            } else if (mode == "on") {
                options.validation = ray::Validation::IfAvailable;
            } else if (mode == "required") {
                options.validation = ray::Validation::Required;
            } else {
                return invalid();
            }
        } else if (!name.starts_with('-') && !options.file) {
            options.file = name;
        } else {
            return make_error(ErrorCode::InvalidArgument, "Unknown option {}. Try --help", name);
        }
    }
    if (options.capture && !options.frames) {
        options.frames = 1;
    }
    if (options.headless && !options.frames) {
        return make_error(ErrorCode::InvalidArgument, "--headless needs --frames or --capture");
    }
    return options;
}

Status print_gpus() {
    const auto gpus = ray::list_gpus();
    if (!gpus) {
        return gpus.error();
    }
    if (gpus.value().empty()) {
        std::puts("No Vulkan GPUs found.");
    }
    for (const auto& gpu : gpus.value()) {
        const std::string line = std::format(
            "{}: {} ({}, Vulkan {}, {} MiB) - {}", gpu.index, gpu.name, ray::to_string(gpu.type),
            gpu.api_version, gpu.device_memory_bytes / (1024 * 1024),
            gpu.rejection_reason.empty() ? "usable" : "NOT usable: " + gpu.rejection_reason);
        std::puts(line.c_str());
    }
    return {};
}

Status save_frame(ray::Renderer& renderer, const ray::FrameInput& input,
                  const std::filesystem::path& path) {
    const auto image = renderer.render_and_capture(input);
    if (!image) {
        return image.error();
    }
    if (!image.value()) {
        return make_error(ErrorCode::Graphics, "There was no frame to capture");
    }
    NF_RETURN_IF_ERROR(write_png(path, *image.value()));
    log::info("example", "Saved {}", display_path(path));
    return {};
}

/// Draws until the window closes or the frame limit is reached. `window` and
/// `platform` are null when running headless.
Status run_frames(const Options& options, Example& example, ray::Renderer& renderer,
                  platform::Platform* platform, platform::Window* window) {
    std::uint32_t frames = 0;
    std::uint32_t frames_this_second = 0;
    auto second_start = Clock::now();

    while (!options.frames || frames < *options.frames) {
        ray::Extent extent = options.size;
        bool take_screenshot = false;
        if (window != nullptr) {
            platform->poll_events();
            const auto size = window->framebuffer_size();
            extent = {size.width, size.height};
            for (const auto& event : window->take_events()) {
                if (std::holds_alternative<platform::CloseRequested>(event)) {
                    return {};
                }
                if (const auto* key = std::get_if<platform::KeyPressed>(&event)) {
                    if (key->key == platform::Key::Escape) {
                        return {};
                    }
                    take_screenshot |= key->key == platform::Key::F12 && !key->repeated;
                }
                example.on_event(event, extent);
            }
        }
        const ray::FrameInput input = example.frame(extent);

        const bool last = options.frames && frames + 1 == *options.frames;
        if (last && options.capture) {
            NF_RETURN_IF_ERROR(save_frame(renderer, input, *options.capture));
        } else if (take_screenshot) {
            // A failed screenshot is no reason to close the program.
            if (const auto saved = save_frame(renderer, input, "nexforge_screenshot.png"); !saved) {
                log::error("example", saved.error());
            }
        } else {
            const auto outcome = renderer.render(input);
            if (!outcome) {
                return outcome.error();
            }
            if (outcome.value() == ray::FrameOutcome::Skipped) {
                if (platform != nullptr) {
                    // Probably minimised. Do not spin while there is nothing to draw.
                    platform->wait_events(std::chrono::milliseconds(100));
                }
                continue;
            }
        }
        ++frames;
        ++frames_this_second;

        const std::chrono::duration<double> elapsed = Clock::now() - second_start;
        if (window != nullptr && elapsed.count() >= 1.0) {
            window->set_title(std::format("{} - {} - {:.0f} FPS", example.title(),
                                          renderer.gpu().name,
                                          frames_this_second / elapsed.count()));
            frames_this_second = 0;
            second_start = Clock::now();
        }
    }
    return {};
}

Status run(const Options& options, Example& example) {
    if (options.list_gpus) {
        return print_gpus();
    }

    if (options.file) {
        NF_RETURN_IF_ERROR(example.set_file(*options.file));
    }

    // Declared in this order so that the renderer is destroyed before the window.
    std::unique_ptr<platform::Platform> platform;
    std::unique_ptr<platform::Window> window;
    if (!options.headless) {
        auto created_platform = platform::Platform::create();
        if (!created_platform) {
            return created_platform.error();
        }
        platform = std::move(created_platform).value();
        auto created_window = platform->create_window(
            {example.title(), {options.size.width, options.size.height}, true});
        if (!created_window) {
            return created_window.error();
        }
        window = std::move(created_window).value();
    }

    ray::RendererDesc desc;
    desc.application_name = example.title();
    desc.surface = window.get();
    desc.validation = options.validation;
    desc.vsync = options.vsync;
    desc.gpu_index = options.gpu;
    auto renderer = ray::Renderer::create(desc);
    if (!renderer) {
        return renderer.error();
    }

    // Runs on every way out of this function, before the renderer is destroyed.
    const std::unique_ptr<Example, void (*)(Example*)> teardown(&example,
                                                                [](Example* e) { e->teardown(); });
    NF_RETURN_IF_ERROR(example.setup(*renderer.value()));

    const auto start = Clock::now();
    NF_RETURN_IF_ERROR(
        run_frames(options, example, *renderer.value(), platform.get(), window.get()));
    const std::chrono::duration<double, std::milli> elapsed = Clock::now() - start;

    const auto stats = renderer.value()->stats();
    if (stats.frames_rendered > 0) {
        log::info("example", "Rendered {} frames, {:.2f} ms per frame on average",
                  stats.frames_rendered,
                  elapsed.count() / static_cast<double>(stats.frames_rendered));
    }
    if (stats.validation_active) {
        log::info("example", "Vulkan validation: {} errors, {} warnings", stats.validation_errors,
                  stats.validation_warnings);
    }
    if (stats.validation_errors > 0) {
        return make_error(ErrorCode::Graphics, "Vulkan validation reported {} errors",
                          stats.validation_errors);
    }
    return {};
}

/// Started by double-click on Windows, the console would close with the program
/// and take the error message with it.
void keep_console_open_after_error() {
#ifdef _WIN32
    DWORD process = 0;
    if (GetConsoleProcessList(&process, 1) == 1) {
        std::puts("\nPress Enter to close.");
        std::getchar();
    }
#endif
}

} // namespace

int run_example(int argc, char** argv, Example& example) {
    default_logger().add_sink(std::make_shared<ConsoleSink>());

    const auto options = parse_options(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
    if (!options) {
        log::error("example", options.error());
        return 2;
    }
    if (options.value().help) {
        std::puts(example.description().c_str());
        std::fwrite(usage.data(), 1, usage.size(), stdout);
        return 0;
    }
    if (options.value().verbose) {
        default_logger().set_level(LogLevel::Debug);
    }
    log::info("example", "NEXFORGE {}", std::string_view(NEXFORGE_VERSION));

    if (const auto status = run(options.value(), example); !status) {
        log::error("example", status.error());
        keep_console_open_after_error();
        return 1;
    }
    return 0;
}

} // namespace nf::examples
