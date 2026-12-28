// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/log.hpp"
#include "nexforge/platform/window.hpp"

#include <vulkan/vulkan_core.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <utility>

namespace nf::platform {
namespace {

/// Returns and clears GLFW's last error.
std::string take_glfw_error() {
    const char* description = nullptr;
    glfwGetError(&description);
    return description != nullptr ? description : "unknown GLFW error";
}

Key to_key(int glfw_key) {
    const auto in_range = [glfw_key](int first, int last, Key first_key) {
        return glfw_key >= first && glfw_key <= last
                   ? static_cast<Key>(static_cast<int>(first_key) + glfw_key - first)
                   : Key::Unknown;
    };
    for (const Key key :
         {in_range(GLFW_KEY_A, GLFW_KEY_Z, Key::A), in_range(GLFW_KEY_0, GLFW_KEY_9, Key::Digit0),
          in_range(GLFW_KEY_F1, GLFW_KEY_F12, Key::F1)}) {
        if (key != Key::Unknown) {
            return key;
        }
    }
    static constexpr std::pair<int, Key> others[] = {
        {GLFW_KEY_ESCAPE, Key::Escape},
        {GLFW_KEY_ENTER, Key::Enter},
        {GLFW_KEY_KP_ENTER, Key::KeypadEnter},
        {GLFW_KEY_TAB, Key::Tab},
        {GLFW_KEY_BACKSPACE, Key::Backspace},
        {GLFW_KEY_INSERT, Key::Insert},
        {GLFW_KEY_DELETE, Key::Delete},
        {GLFW_KEY_SPACE, Key::Space},
        {GLFW_KEY_LEFT, Key::Left},
        {GLFW_KEY_RIGHT, Key::Right},
        {GLFW_KEY_UP, Key::Up},
        {GLFW_KEY_DOWN, Key::Down},
        {GLFW_KEY_HOME, Key::Home},
        {GLFW_KEY_END, Key::End},
        {GLFW_KEY_PAGE_UP, Key::PageUp},
        {GLFW_KEY_PAGE_DOWN, Key::PageDown},
        {GLFW_KEY_LEFT_SHIFT, Key::LeftShift},
        {GLFW_KEY_RIGHT_SHIFT, Key::RightShift},
        {GLFW_KEY_LEFT_CONTROL, Key::LeftControl},
        {GLFW_KEY_RIGHT_CONTROL, Key::RightControl},
        {GLFW_KEY_LEFT_ALT, Key::LeftAlt},
        {GLFW_KEY_RIGHT_ALT, Key::RightAlt},
        {GLFW_KEY_LEFT_SUPER, Key::LeftSuper},
        {GLFW_KEY_RIGHT_SUPER, Key::RightSuper},
    };
    for (const auto& [from, to] : others) {
        if (glfw_key == from) {
            return to;
        }
    }
    return Key::Unknown;
}

int to_glfw_cursor(CursorShape shape) {
    switch (shape) {
    case CursorShape::Arrow:
        return GLFW_ARROW_CURSOR;
    case CursorShape::Text:
        return GLFW_IBEAM_CURSOR;
    case CursorShape::Hand:
        return GLFW_POINTING_HAND_CURSOR;
    case CursorShape::ResizeHorizontal:
        return GLFW_RESIZE_EW_CURSOR;
    case CursorShape::ResizeVertical:
        return GLFW_RESIZE_NS_CURSOR;
    case CursorShape::ResizeDiagonalDown:
        return GLFW_RESIZE_NWSE_CURSOR;
    case CursorShape::ResizeDiagonalUp:
        return GLFW_RESIZE_NESW_CURSOR;
    case CursorShape::ResizeAll:
        return GLFW_RESIZE_ALL_CURSOR;
    case CursorShape::NotAllowed:
        return GLFW_NOT_ALLOWED_CURSOR;
    }
    return GLFW_ARROW_CURSOR;
}

MouseButton to_mouse_button(int glfw_button) {
    switch (glfw_button) {
    case GLFW_MOUSE_BUTTON_LEFT:
        return MouseButton::Left;
    case GLFW_MOUSE_BUTTON_RIGHT:
        return MouseButton::Right;
    case GLFW_MOUSE_BUTTON_MIDDLE:
        return MouseButton::Middle;
    default:
        return MouseButton::Other;
    }
}

Size to_size(int width, int height) {
    return {static_cast<std::uint32_t>(width > 0 ? width : 0),
            static_cast<std::uint32_t>(height > 0 ? height : 0)};
}

class GlfwWindow final : public Window {
  public:
    GlfwWindow(std::shared_ptr<void> library, GLFWwindow* handle)
        : library_(std::move(library)), handle_(handle) {
        glfwSetWindowUserPointer(handle_, this);
        glfwSetWindowCloseCallback(handle_, [](GLFWwindow* window) {
            // The application decides whether to close, after seeing the event.
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            from(window).events_.emplace_back(CloseRequested{});
        });
        glfwSetFramebufferSizeCallback(handle_, [](GLFWwindow* window, int width, int height) {
            from(window).events_.emplace_back(FramebufferResized{to_size(width, height)});
        });
        glfwSetMouseButtonCallback(handle_, [](GLFWwindow* window, int button, int action, int) {
            from(window).events_.emplace_back(
                MouseButtonChanged{to_mouse_button(button), action == GLFW_PRESS});
        });
        glfwSetCursorPosCallback(handle_, [](GLFWwindow* window, double x, double y) {
            from(window).add_mouse_move(x, y);
        });
        glfwSetScrollCallback(handle_, [](GLFWwindow* window, double, double steps) {
            from(window).events_.emplace_back(MouseScrolled{static_cast<float>(steps)});
        });
        glfwSetKeyCallback(handle_, [](GLFWwindow* window, int key, int, int action, int) {
            if (action == GLFW_RELEASE) {
                from(window).events_.emplace_back(KeyReleased{to_key(key)});
            } else {
                from(window).events_.emplace_back(KeyPressed{to_key(key), action == GLFW_REPEAT});
            }
        });
        glfwSetCharCallback(handle_, [](GLFWwindow* window, unsigned int character) {
            from(window).events_.emplace_back(TextEntered{character});
        });
    }

    ~GlfwWindow() override {
        glfwDestroyWindow(handle_);
        glfwDestroyCursor(cursor_);
    }

    Size framebuffer_size() const override {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(handle_, &width, &height);
        return to_size(width, height);
    }

    void set_title(const std::string& title) override {
        glfwSetWindowTitle(handle_, title.c_str());
    }

    void set_size(Size size) override {
        glfwSetWindowSize(handle_, static_cast<int>(size.width), static_cast<int>(size.height));
    }

    float content_scale() const override {
        float x = 1.0F;
        float y = 1.0F;
        glfwGetWindowContentScale(handle_, &x, &y);
        return x > 0.0F ? x : 1.0F;
    }

    void set_cursor(CursorShape shape) override {
        if (shape == cursor_shape_) {
            return;
        }
        // Null, if the system has no such cursor, means the arrow.
        GLFWcursor* cursor =
            shape == CursorShape::Arrow ? nullptr : glfwCreateStandardCursor(to_glfw_cursor(shape));
        glfwSetCursor(handle_, cursor);
        glfwDestroyCursor(cursor_);
        cursor_ = cursor;
        cursor_shape_ = shape;
    }

    std::string clipboard_text() const override {
        const char* text = glfwGetClipboardString(handle_);
        return text != nullptr ? text : "";
    }

    void set_clipboard_text(const std::string& text) override {
        glfwSetClipboardString(handle_, text.c_str());
    }

    std::vector<Event> take_events() override { return std::exchange(events_, {}); }

    Result<std::vector<std::string>> required_instance_extensions() const override {
        std::uint32_t count = 0;
        const char** names = glfwGetRequiredInstanceExtensions(&count);
        if (names == nullptr) {
            return make_error(ErrorCode::Unsupported, "Vulkan cannot present to this desktop: {}",
                              take_glfw_error());
        }
        return std::vector<std::string>(names, names + count);
    }

    Result<std::uint64_t> create_surface(void* vk_instance) const override {
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        const VkResult result = glfwCreateWindowSurface(static_cast<VkInstance>(vk_instance),
                                                        handle_, nullptr, &surface);
        if (result != VK_SUCCESS) {
            return make_error(ErrorCode::Platform,
                              "Cannot create a Vulkan surface: {} (VkResult {})", take_glfw_error(),
                              static_cast<int>(result));
        }
        return reinterpret_cast<std::uint64_t>(surface);
    }

  private:
    /// GLFW reports screen coordinates, which are not pixels on every system.
    void add_mouse_move(double x, double y) {
        int width = 0;
        int height = 0;
        glfwGetWindowSize(handle_, &width, &height);
        if (width > 0 && height > 0) {
            const Size pixels = framebuffer_size();
            events_.emplace_back(MouseMoved{static_cast<float>(x * pixels.width / width),
                                            static_cast<float>(y * pixels.height / height)});
        }
    }

    static GlfwWindow& from(GLFWwindow* window) {
        return *static_cast<GlfwWindow*>(glfwGetWindowUserPointer(window));
    }

    std::shared_ptr<void> library_; // Keeps GLFW initialised until the window is gone.
    GLFWwindow* handle_;
    GLFWcursor* cursor_ = nullptr;
    CursorShape cursor_shape_ = CursorShape::Arrow;
    std::vector<Event> events_;
};

} // namespace

/// Owns GLFW's global state.
class Platform::Library {
  public:
    Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    ~Library() { glfwTerminate(); }
};

Platform::Platform(std::shared_ptr<Library> library) : library_(std::move(library)) {}
Platform::~Platform() = default;

Result<std::unique_ptr<Platform>> Platform::create() {
    if (glfwInit() == GLFW_FALSE) {
        return make_error(ErrorCode::Platform, "Cannot start the window system: {}",
                          take_glfw_error());
    }
    log::debug("platform", "GLFW {}", glfwGetVersionString());
    return std::unique_ptr<Platform>(new Platform(std::make_shared<Library>()));
}

Result<std::unique_ptr<Window>> Platform::create_window(const WindowDesc& desc) {
    if (desc.size.width == 0 || desc.size.height == 0) {
        return make_error(ErrorCode::InvalidArgument, "A window cannot be created with size {}x{}",
                          desc.size.width, desc.size.height);
    }
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, desc.visible ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    GLFWwindow* handle =
        glfwCreateWindow(static_cast<int>(desc.size.width), static_cast<int>(desc.size.height),
                         desc.title.c_str(), nullptr, nullptr);
    if (handle == nullptr) {
        return make_error(ErrorCode::Platform, "Cannot create a window: {}", take_glfw_error());
    }
    return std::unique_ptr<Window>(std::make_unique<GlfwWindow>(library_, handle));
}

void Platform::poll_events() { glfwPollEvents(); }

void Platform::wait_events(std::chrono::duration<double> timeout) {
    glfwWaitEventsTimeout(timeout.count());
}

} // namespace nf::platform
