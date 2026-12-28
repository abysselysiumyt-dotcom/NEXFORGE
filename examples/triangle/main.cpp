// SPDX-License-Identifier: Apache-2.0
//
// Opens a window and draws the first NEXFORGE triangle.
// Run with --help for the options.

#include "nexforge/core/image.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/platform/window.hpp"
#include "nexforge/ray/renderer.hpp"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::string_view usage =
    R"(Usage: nexforge_triangle [options]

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
constexpr auto default_validation = nf::ray::Validation::Off;
#else
constexpr auto default_validation = nf::ray::Validation::IfAvailable;
#endif

constexpr nf::ray::Colour background{0.01F, 0.012F, 0.02F, 1.0F};

struct Options {
    bool help = false;
    bool list_gpus = false;
    bool headless = false;
    bool vsync = true;
    bool verbose = false;
    std::optional<std::uint32_t> gpu;
    std::optional<std::uint32_t> frames;
    std::optional<std::filesystem::path> capture;
    nf::ray::Extent size{1280, 720};
    nf::ray::Validation validation = default_validation;
};

std::optional<std::uint32_t> parse_number(std::string_view text) {
    std::uint32_t value = 0;
    const char *end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, value);
    return error == std::errc{} && parsed_to == end ? std::optional(value) : std::nullopt;
}

std::optional<nf::ray::Extent> parse_size(std::string_view text) {
    const auto separator = text.find('x');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }
    const auto width = parse_number(text.substr(0, separator));
    const auto height = parse_number(text.substr(separator + 1));
    if (!width || !height || *width == 0 || *height == 0) {
        return std::nullopt;
    }
    return nf::ray::Extent{*width, *height};
}

nf::Result<Options> parse_options(std::span<char *> arguments) {
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view name = arguments[i];
        const auto invalid = [&] {
            return nf::make_error(nf::ErrorCode::InvalidArgument,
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
                options.validation = nf::ray::Validation::Off;
            } else if (mode == "on") {
                options.validation = nf::ray::Validation::IfAvailable;
            } else if (mode == "required") {
                options.validation = nf::ray::Validation::Required;
            } else {
                return invalid();
            }
        } else {
            return nf::make_error(nf::ErrorCode::InvalidArgument, "Unknown option {}. Try --help",
                                  name);
        }
    }
    if (options.capture && !options.frames) {
        options.frames = 1;
    }
    if (options.headless && !options.frames) {
        return nf::make_error(nf::ErrorCode::InvalidArgument,
                              "--headless needs --frames or --capture");
    }
    return options;
}

nf::Status print_gpus() {
    const auto gpus = nf::ray::list_gpus();
    if (!gpus) {
        return gpus.error();
    }
    if (gpus.value().empty()) {
        std::puts("No Vulkan GPUs found.");
    }
    for (const auto &gpu : gpus.value()) {
        const std::string line = std::format(
            "{}: {} ({}, Vulkan {}, {} MiB) - {}", gpu.index, gpu.name,
            nf::ray::to_string(gpu.type), gpu.api_version, gpu.device_memory_bytes / (1024 * 1024),
            gpu.rejection_reason.empty() ? "usable" : "NOT usable: " + gpu.rejection_reason);
        std::puts(line.c_str());
    }
    return {};
}

nf::Status save_frame(nf::ray::Renderer &renderer, const nf::ray::FrameInput &input,
                      const std::filesystem::path &path) {
    const auto image = renderer.render_and_capture(input);
    if (!image) {
        return image.error();
    }
    if (!image.value()) {
        return nf::make_error(nf::ErrorCode::Graphics, "There was no frame to capture");
    }
    NF_RETURN_IF_ERROR(nf::write_png(path, *image.value()));
    nf::log::info("triangle", "Saved {}", nf::display_path(path));
    return {};
}

/// Draws until the window closes or the frame limit is reached. `window` and
/// `platform` are null when running headless.
nf::Status run_frames(const Options &options, nf::ray::Renderer &renderer,
                      nf::platform::Platform *platform, nf::platform::Window *window) {
    std::uint32_t frames = 0;
    std::uint32_t frames_this_second = 0;
    auto second_start = Clock::now();

    while (!options.frames || frames < *options.frames) {
        nf::ray::FrameInput input{options.size, background};
        bool take_screenshot = false;
        if (window != nullptr) {
            platform->poll_events();
            for (const auto &event : window->take_events()) {
                if (std::holds_alternative<nf::platform::CloseRequested>(event)) {
                    return {};
                }
                if (const auto *key = std::get_if<nf::platform::KeyPressed>(&event)) {
                    if (key->key == nf::platform::Key::Escape) {
                        return {};
                    }
                    take_screenshot |= key->key == nf::platform::Key::F12 && !key->repeated;
                }
            }
            const auto size = window->framebuffer_size();
            input.extent = {size.width, size.height};
        }

        const bool last = options.frames && frames + 1 == *options.frames;
        if (last && options.capture) {
            NF_RETURN_IF_ERROR(save_frame(renderer, input, *options.capture));
        } else if (take_screenshot) {
            // A failed screenshot is no reason to close the program.
            if (const auto saved = save_frame(renderer, input, "nexforge_screenshot.png"); !saved) {
                nf::log::error("triangle", saved.error());
            }
        } else {
            const auto outcome = renderer.render(input);
            if (!outcome) {
                return outcome.error();
            }
            if (outcome.value() == nf::ray::FrameOutcome::Skipped) {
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
            window->set_title(std::format("NEXFORGE triangle - {} - {:.0f} FPS",
                                          renderer.gpu().name,
                                          frames_this_second / elapsed.count()));
            frames_this_second = 0;
            second_start = Clock::now();
        }
    }
    return {};
}

nf::Status run(const Options &options) {
    if (options.list_gpus) {
        return print_gpus();
    }

    // Declared in this order so that the renderer is destroyed before the window.
    std::unique_ptr<nf::platform::Platform> platform;
    std::unique_ptr<nf::platform::Window> window;
    if (!options.headless) {
        auto created_platform = nf::platform::Platform::create();
        if (!created_platform) {
            return created_platform.error();
        }
        platform = std::move(created_platform).value();
        auto created_window = platform->create_window(
            {"NEXFORGE triangle", {options.size.width, options.size.height}, true});
        if (!created_window) {
            return created_window.error();
        }
        window = std::move(created_window).value();
    }

    nf::ray::RendererDesc desc;
    desc.application_name = "NEXFORGE triangle";
    desc.surface = window.get();
    desc.validation = options.validation;
    desc.vsync = options.vsync;
    desc.gpu_index = options.gpu;
    auto renderer = nf::ray::Renderer::create(desc);
    if (!renderer) {
        return renderer.error();
    }

    const auto start = Clock::now();
    NF_RETURN_IF_ERROR(run_frames(options, *renderer.value(), platform.get(), window.get()));
    const std::chrono::duration<double, std::milli> elapsed = Clock::now() - start;

    const auto stats = renderer.value()->stats();
    if (stats.frames_rendered > 0) {
        nf::log::info("triangle", "Rendered {} frames, {:.2f} ms per frame on average",
                      stats.frames_rendered,
                      elapsed.count() / static_cast<double>(stats.frames_rendered));
    }
    if (stats.validation_active) {
        nf::log::info("triangle", "Vulkan validation: {} errors, {} warnings",
                      stats.validation_errors, stats.validation_warnings);
    }
    if (stats.validation_errors > 0) {
        return nf::make_error(nf::ErrorCode::Graphics, "Vulkan validation reported {} errors",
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

int main(int argc, char **argv) {
    nf::default_logger().add_sink(std::make_shared<nf::ConsoleSink>());

    const auto options = parse_options(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
    if (!options) {
        nf::log::error("triangle", options.error());
        return 2;
    }
    if (options.value().help) {
        std::fwrite(usage.data(), 1, usage.size(), stdout);
        return 0;
    }
    if (options.value().verbose) {
        nf::default_logger().set_level(nf::LogLevel::Debug);
    }
    nf::log::info("triangle", "NEXFORGE {}", std::string_view(NEXFORGE_VERSION));

    if (const auto status = run(options.value()); !status) {
        nf::log::error("triangle", status.error());
        keep_console_open_after_error();
        return 1;
    }
    return 0;
}
