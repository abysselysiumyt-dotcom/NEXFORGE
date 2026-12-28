// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/platform/vulkan_surface.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace nf::platform {

struct Size {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    friend bool operator==(const Size&, const Size&) = default;
};

/// Only the keys something uses. Extend this together with the feature that
/// needs a new key.
enum class Key { Unknown, Escape, F12 };

enum class MouseButton { Left, Right, Middle, Other };

struct CloseRequested {};
struct FramebufferResized {
    Size size;
};
struct KeyPressed {
    Key key = Key::Unknown;
    bool repeated = false;
};

struct MouseButtonChanged {
    MouseButton button = MouseButton::Other;
    bool pressed = false;
};
/// In framebuffer pixels from the top left. While a button is held, positions
/// outside the window are reported too.
struct MouseMoved {
    float x = 0.0F;
    float y = 0.0F;
};
/// Positive when the wheel turns away from the user. Touchpads send fractions.
struct MouseScrolled {
    float steps = 0.0F;
};

using Event = std::variant<CloseRequested, FramebufferResized, KeyPressed, MouseButtonChanged,
                           MouseMoved, MouseScrolled>;

struct WindowDesc {
    std::string title = "NEXFORGE";
    Size size{1280, 720}; ///< In screen coordinates, which can differ from pixels.
    bool visible = true;
};

/// A desktop window. Use only from the main thread, as desktop window systems
/// require. The Platform library state stays alive while any window exists.
class Window : public VulkanSurfaceProvider {
  public:
    /// Size in pixels. Zero while the window is minimised.
    [[nodiscard]] virtual Size framebuffer_size() const = 0;
    virtual void set_title(const std::string& title) = 0;
    virtual void set_size(Size size) = 0;
    /// Returns the events since the last call, oldest first.
    [[nodiscard]] virtual std::vector<Event> take_events() = 0;
};

/// Access to the window system. Use only from the main thread.
class Platform {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Platform>> create();

    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;
    ~Platform();

    [[nodiscard]] Result<std::unique_ptr<Window>> create_window(const WindowDesc& desc);

    /// Handles pending window-system messages without blocking.
    void poll_events();
    /// Sleeps until a message arrives or the timeout passes.
    void wait_events(std::chrono::duration<double> timeout);

  private:
    class Library;
    explicit Platform(std::shared_ptr<Library> library);
    std::shared_ptr<Library> library_;
};

} // namespace nf::platform
