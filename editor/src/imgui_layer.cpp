// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"

#include "embedded/roboto_medium.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace nf::editor {
namespace {

// Ray reads ImGui's triangles directly, so both must mean the same bytes.
static_assert(sizeof(ray::UiVertex) == sizeof(ImDrawVert));
static_assert(offsetof(ray::UiVertex, position) == offsetof(ImDrawVert, pos));
static_assert(offsetof(ray::UiVertex, uv) == offsetof(ImDrawVert, uv));
static_assert(offsetof(ray::UiVertex, colour) == offsetof(ImDrawVert, col));
static_assert(sizeof(std::uint16_t) == sizeof(ImDrawIdx));
static_assert(sizeof(ImTextureID) == 8);

ray::TextureHandle to_handle(ImTextureID id) {
    return {static_cast<std::uint32_t>(id), static_cast<std::uint32_t>(id >> 32U)};
}

ImGuiKey to_imgui_key(platform::Key key) {
    using platform::Key;
    const auto in_range = [key](Key first, Key last,
                                ImGuiKey imgui_first) -> std::optional<ImGuiKey> {
        if (key < first || key > last) {
            return std::nullopt;
        }
        return static_cast<ImGuiKey>(static_cast<int>(imgui_first) + static_cast<int>(key) -
                                     static_cast<int>(first));
    };
    for (const auto& match :
         {in_range(Key::A, Key::Z, ImGuiKey_A), in_range(Key::Digit0, Key::Digit9, ImGuiKey_0),
          in_range(Key::F1, Key::F12, ImGuiKey_F1)}) {
        if (match) {
            return *match;
        }
    }
    switch (key) {
    case Key::Escape:
        return ImGuiKey_Escape;
    case Key::Enter:
        return ImGuiKey_Enter;
    case Key::KeypadEnter:
        return ImGuiKey_KeypadEnter;
    case Key::Tab:
        return ImGuiKey_Tab;
    case Key::Backspace:
        return ImGuiKey_Backspace;
    case Key::Insert:
        return ImGuiKey_Insert;
    case Key::Delete:
        return ImGuiKey_Delete;
    case Key::Space:
        return ImGuiKey_Space;
    case Key::Left:
        return ImGuiKey_LeftArrow;
    case Key::Right:
        return ImGuiKey_RightArrow;
    case Key::Up:
        return ImGuiKey_UpArrow;
    case Key::Down:
        return ImGuiKey_DownArrow;
    case Key::Home:
        return ImGuiKey_Home;
    case Key::End:
        return ImGuiKey_End;
    case Key::PageUp:
        return ImGuiKey_PageUp;
    case Key::PageDown:
        return ImGuiKey_PageDown;
    case Key::LeftShift:
        return ImGuiKey_LeftShift;
    case Key::RightShift:
        return ImGuiKey_RightShift;
    case Key::LeftControl:
        return ImGuiKey_LeftCtrl;
    case Key::RightControl:
        return ImGuiKey_RightCtrl;
    case Key::LeftAlt:
        return ImGuiKey_LeftAlt;
    case Key::RightAlt:
        return ImGuiKey_RightAlt;
    case Key::LeftSuper:
        return ImGuiKey_LeftSuper;
    case Key::RightSuper:
        return ImGuiKey_RightSuper;
    default:
        return ImGuiKey_None;
    }
}

/// The modifier that a key stands for, for example Ctrl for both control keys.
ImGuiKey to_modifier(platform::Key key) {
    using platform::Key;
    switch (key) {
    case Key::LeftShift:
    case Key::RightShift:
        return ImGuiMod_Shift;
    case Key::LeftControl:
    case Key::RightControl:
        return ImGuiMod_Ctrl;
    case Key::LeftAlt:
    case Key::RightAlt:
        return ImGuiMod_Alt;
    case Key::LeftSuper:
    case Key::RightSuper:
        return ImGuiMod_Super;
    default:
        return ImGuiKey_None;
    }
}

platform::CursorShape to_cursor_shape(ImGuiMouseCursor cursor) {
    using platform::CursorShape;
    switch (cursor) {
    case ImGuiMouseCursor_TextInput:
        return CursorShape::Text;
    case ImGuiMouseCursor_Hand:
        return CursorShape::Hand;
    case ImGuiMouseCursor_ResizeEW:
        return CursorShape::ResizeHorizontal;
    case ImGuiMouseCursor_ResizeNS:
        return CursorShape::ResizeVertical;
    case ImGuiMouseCursor_ResizeNWSE:
        return CursorShape::ResizeDiagonalDown;
    case ImGuiMouseCursor_ResizeNESW:
        return CursorShape::ResizeDiagonalUp;
    case ImGuiMouseCursor_ResizeAll:
        return CursorShape::ResizeAll;
    case ImGuiMouseCursor_NotAllowed:
        return CursorShape::NotAllowed;
    default:
        return CursorShape::Arrow;
    }
}

void apply_style(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0F;
    style.FrameRounding = 3.0F;
    style.PopupRounding = 4.0F;
    style.TabRounding = 3.0F;
    style.FramePadding = {8.0F, 4.0F};
    style.ItemSpacing = {8.0F, 6.0F};
    style.WindowBorderSize = 0.0F;
    style.ScaleAllSizes(scale);
    style.FontSizeBase = 16.0F;
    style.FontScaleDpi = scale;

    ImVec4* colours = style.Colors;
    const ImVec4 accent{0.96F, 0.55F, 0.16F, 1.0F};
    const auto with_alpha = [](ImVec4 colour, float alpha) {
        colour.w = alpha;
        return colour;
    };
    colours[ImGuiCol_Text] = {0.90F, 0.91F, 0.93F, 1.0F};
    colours[ImGuiCol_TextDisabled] = {0.55F, 0.57F, 0.61F, 1.0F};
    colours[ImGuiCol_WindowBg] = {0.115F, 0.122F, 0.137F, 1.0F};
    colours[ImGuiCol_PopupBg] = {0.140F, 0.148F, 0.165F, 1.0F};
    colours[ImGuiCol_MenuBarBg] = {0.086F, 0.092F, 0.106F, 1.0F};
    colours[ImGuiCol_TitleBg] = colours[ImGuiCol_MenuBarBg];
    colours[ImGuiCol_TitleBgActive] = colours[ImGuiCol_MenuBarBg];
    colours[ImGuiCol_FrameBg] = {0.180F, 0.190F, 0.212F, 1.0F};
    colours[ImGuiCol_FrameBgHovered] = {0.225F, 0.237F, 0.263F, 1.0F};
    colours[ImGuiCol_FrameBgActive] = {0.255F, 0.268F, 0.297F, 1.0F};
    colours[ImGuiCol_Button] = {0.215F, 0.227F, 0.253F, 1.0F};
    colours[ImGuiCol_ButtonHovered] = {0.275F, 0.290F, 0.322F, 1.0F};
    colours[ImGuiCol_ButtonActive] = with_alpha(accent, 0.65F);
    colours[ImGuiCol_Header] = with_alpha(accent, 0.50F);
    colours[ImGuiCol_HeaderHovered] = {0.225F, 0.237F, 0.263F, 1.0F};
    colours[ImGuiCol_HeaderActive] = with_alpha(accent, 0.60F);
    colours[ImGuiCol_CheckMark] = accent;
    colours[ImGuiCol_SliderGrab] = accent;
    colours[ImGuiCol_SliderGrabActive] = accent;
    colours[ImGuiCol_Separator] = {0.200F, 0.210F, 0.235F, 1.0F};
    colours[ImGuiCol_SeparatorHovered] = with_alpha(accent, 0.6F);
    colours[ImGuiCol_SeparatorActive] = accent;
    colours[ImGuiCol_ResizeGripHovered] = with_alpha(accent, 0.6F);
    colours[ImGuiCol_ResizeGripActive] = accent;
    colours[ImGuiCol_Tab] = colours[ImGuiCol_MenuBarBg];
    colours[ImGuiCol_TabHovered] = colours[ImGuiCol_ButtonHovered];
    colours[ImGuiCol_TabSelected] = colours[ImGuiCol_WindowBg];
    colours[ImGuiCol_TabSelectedOverline] = accent;
    colours[ImGuiCol_TabDimmed] = colours[ImGuiCol_MenuBarBg];
    colours[ImGuiCol_TabDimmedSelected] = colours[ImGuiCol_WindowBg];
    colours[ImGuiCol_DockingPreview] = with_alpha(accent, 0.5F);
    colours[ImGuiCol_TextSelectedBg] = with_alpha(accent, 0.35F);
    colours[ImGuiCol_DragDropTarget] = accent;
    colours[ImGuiCol_NavCursor] = accent;
}

} // namespace

ImGuiLayer::ImGuiLayer(ray::Renderer& renderer, platform::Window* window,
                       std::filesystem::path layout_file, float scale)
    : renderer_(renderer), window_(window), layout_file_(std::move(layout_file)),
      context_(ImGui::CreateContext()) {
    ImGui::SetCurrentContext(context_);
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "NEXFORGE Ray";
    io.BackendPlatformName = "NEXFORGE platform";
    io.BackendFlags |=
        ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    // ImGui would open the file by itself, without support for all Windows paths.
    io.IniFilename = nullptr;
    if (!layout_file_.empty()) {
        if (const auto layout = read_file(layout_file_, 1024 * 1024)) {
            ImGui::LoadIniSettingsFromMemory(layout.value().data(), layout.value().size());
        }
    }

    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    // ImGui only reads from this, although its interface does not say so.
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(roboto_medium),
                                   static_cast<int>(sizeof(roboto_medium)), 0.0F, &font);
    apply_style(scale);

    if (window_ != nullptr) {
        ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
        platform_io.Platform_ClipboardUserData = this;
        platform_io.Platform_GetClipboardTextFn = [](ImGuiContext*) {
            auto& self =
                *static_cast<ImGuiLayer*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
            self.clipboard_ = self.window_->clipboard_text();
            return self.clipboard_.c_str();
        };
        platform_io.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
            auto& self =
                *static_cast<ImGuiLayer*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
            self.window_->set_clipboard_text(text);
        };
    }
}

ImGuiLayer::~ImGuiLayer() {
    ImGui::SetCurrentContext(context_);
    save_layout();
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
        if (texture->TexID != ImTextureID_Invalid) {
            (void)renderer_.destroy_texture(to_handle(texture->TexID));
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
    ImGui::DestroyContext(context_);
}

ImTextureID ImGuiLayer::texture_id(ray::TextureHandle texture) {
    // Never 0, which ImGui treats as "no texture", since generations start at 1.
    return (ImTextureID{texture.generation} << 32U) | texture.index;
}

void ImGuiLayer::feed_events() {
    // When frames take long, "Z down" and "Ctrl up" can both arrive between two of them.
    // ImGui would then see Z without Ctrl, and Ctrl+Z would do nothing. So once a key was
    // pressed, releasing Ctrl, Shift and so on has to wait for the next frame.
    bool key_pressed = false;
    while (!waiting_.empty()) {
        const platform::Event& event = waiting_.front();
        const auto* released = std::get_if<platform::KeyReleased>(&event);
        if (key_pressed && released != nullptr && to_modifier(released->key) != ImGuiKey_None) {
            break;
        }
        const auto* pressed = std::get_if<platform::KeyPressed>(&event);
        key_pressed |= pressed != nullptr && to_modifier(pressed->key) == ImGuiKey_None;
        feed(event);
        waiting_.pop_front();
    }
}

void ImGuiLayer::feed(const platform::Event& event) {
    ImGuiIO& io = ImGui::GetIO();
    const auto key_event = [&io](platform::Key key, bool down) {
        if (const ImGuiKey modifier = to_modifier(key); modifier != ImGuiKey_None) {
            io.AddKeyEvent(modifier, down);
        }
        if (const ImGuiKey imgui_key = to_imgui_key(key); imgui_key != ImGuiKey_None) {
            io.AddKeyEvent(imgui_key, down);
        }
    };
    if (const auto* pressed = std::get_if<platform::KeyPressed>(&event)) {
        // ImGui repeats keys by itself.
        if (!pressed->repeated) {
            key_event(pressed->key, true);
        }
    } else if (const auto* released = std::get_if<platform::KeyReleased>(&event)) {
        key_event(released->key, false);
    } else if (const auto* text = std::get_if<platform::TextEntered>(&event)) {
        io.AddInputCharacter(static_cast<unsigned int>(text->character));
    } else if (const auto* move = std::get_if<platform::MouseMoved>(&event)) {
        io.AddMousePosEvent(move->x, move->y);
    } else if (const auto* scroll = std::get_if<platform::MouseScrolled>(&event)) {
        io.AddMouseWheelEvent(0.0F, scroll->steps);
    } else if (const auto* button = std::get_if<platform::MouseButtonChanged>(&event)) {
        switch (button->button) {
        case platform::MouseButton::Left:
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, button->pressed);
            break;
        case platform::MouseButton::Right:
            io.AddMouseButtonEvent(ImGuiMouseButton_Right, button->pressed);
            break;
        case platform::MouseButton::Middle:
            io.AddMouseButtonEvent(ImGuiMouseButton_Middle, button->pressed);
            break;
        case platform::MouseButton::Other:
            break;
        }
    }
}

void ImGuiLayer::begin_frame(ray::Extent extent, float seconds) {
    ImGui::SetCurrentContext(context_);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(extent.width), static_cast<float>(extent.height)};
    io.DeltaTime = std::clamp(seconds, 1e-4F, 1.0F); // ImGui requires more than 0.
    if (window_ != nullptr) {
        window_->set_cursor(to_cursor_shape(ImGui::GetMouseCursor()));
    }
    feed_events();
    ImGui::NewFrame();
}

Status ImGuiLayer::update_textures(ImVector<ImTextureData*>& textures) {
    for (ImTextureData* texture : textures) {
        if (texture->Status == ImTextureStatus_OK || texture->Status == ImTextureStatus_Destroyed) {
            continue;
        }
        const ImTextureID old = texture->TexID;
        if (texture->Status == ImTextureStatus_WantDestroy) {
            // Frames in progress may still use it. Ray takes care of that.
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        } else {
            // Changed glyphs replace the whole texture. This happens only when a
            // character or size is used for the first time.
            if (texture->Format != ImTextureFormat_RGBA32) {
                return make_error(ErrorCode::Unsupported, "Unexpected font texture format");
            }
            Image image{static_cast<std::uint32_t>(texture->Width),
                        static_cast<std::uint32_t>(texture->Height),
                        {}};
            const auto* pixels = static_cast<const std::uint8_t*>(texture->GetPixels());
            image.pixels.assign(pixels, pixels + texture->GetSizeInBytes());
            const auto created = renderer_.create_texture(image);
            if (!created) {
                return created.error();
            }
            texture->SetTexID(texture_id(created.value()));
            texture->SetStatus(ImTextureStatus_OK);
        }
        if (old != ImTextureID_Invalid) {
            NF_RETURN_IF_ERROR(renderer_.destroy_texture(to_handle(old)));
        }
    }
    return {};
}

Result<ray::UiDrawData> ImGuiLayer::end_frame() {
    ImGui::Render();
    ImDrawData& data = *ImGui::GetDrawData();
    if (data.Textures != nullptr) {
        NF_RETURN_IF_ERROR(update_textures(*data.Textures));
    }
    if (ImGui::GetIO().WantSaveIniSettings) {
        save_layout();
        ImGui::GetIO().WantSaveIniSettings = false;
    }

    std::size_t command_count = 0;
    for (const ImDrawList* list : data.CmdLists) {
        command_count += static_cast<std::size_t>(list->CmdBuffer.Size);
    }
    commands_.clear();
    commands_.reserve(command_count); // The lists point into it, so it must not move.
    lists_.clear();
    for (const ImDrawList* list : data.CmdLists) {
        const std::size_t first = commands_.size();
        for (const ImDrawCmd& command : list->CmdBuffer) {
            // Callbacks are not used by the editor.
            if (command.UserCallback == nullptr && command.ElemCount > 0) {
                commands_.push_back({to_handle(command.GetTexID()),
                                     {command.ClipRect.x, command.ClipRect.y},
                                     {command.ClipRect.z, command.ClipRect.w},
                                     command.IdxOffset,
                                     command.ElemCount,
                                     command.VtxOffset});
            }
        }
        lists_.push_back({{reinterpret_cast<const ray::UiVertex*>(list->VtxBuffer.Data),
                           static_cast<std::size_t>(list->VtxBuffer.Size)},
                          {list->IdxBuffer.Data, static_cast<std::size_t>(list->IdxBuffer.Size)},
                          std::span(commands_).subspan(first)});
    }
    return ray::UiDrawData{lists_};
}

void ImGuiLayer::save_layout() {
    if (layout_file_.empty()) {
        return;
    }
    std::size_t size = 0;
    const char* text = ImGui::SaveIniSettingsToMemory(&size);
    if (const auto saved = write_file_atomic(layout_file_, {text, size}); !saved) {
        log::warning("studio", "The panel layout was not saved: {}", saved.error().message);
        layout_file_.clear(); // Do not repeat this every few seconds.
    }
}

} // namespace nf::editor
