// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/studio.hpp"

#include "file_browser.hpp"
#include "imgui_layer.hpp"
#include "nexforge/platform/system.hpp"
#include "panels/panels.hpp"

#include <imgui.h>
// For arranging the panels the first time. ImGui has no public way to do that.
#include <imgui_internal.h>

#include <array>
#include <system_error>
#include <utility>

namespace nf::editor {

class Studio::Impl {
  public:
    Impl(const StudioDesc& desc, std::unique_ptr<SceneRenderer> scene_renderer)
        : imgui_(*desc.renderer, desc.window, desc.layout_file, desc.scale),
          scene_renderer_(std::move(scene_renderer)), console_(desc.log),
          viewport_(*desc.renderer) {}

    void on_event(const platform::Event& event) {
        if (std::holds_alternative<platform::CloseRequested>(event)) {
            request(Action::Exit);
        } else {
            imgui_.on_event(event);
        }
    }

    [[nodiscard]] Result<ray::FrameInput> frame(ray::Extent extent, float seconds);
    [[nodiscard]] Status open(const std::filesystem::path& path);
    [[nodiscard]] std::string title() const;

    [[nodiscard]] Document& document() { return document_; }
    [[nodiscard]] bool should_close() const { return should_close_; }

  private:
    /// Things that give up the current document.
    enum class Action { None, New, Open, Exit };

    /// Does it, after asking about unsaved changes if there are any.
    void request(Action action);
    void perform(Action action);
    void save();
    void save_as();
    void save_to(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path suggested_path() const;

    void handle_shortcuts();
    void draw_menu();
    void draw_layout();
    void draw_unsaved_dialog();
    void draw_file_browser();
    void delete_selected() { report(document_.destroy_selected()); }
    void duplicate_selected() { report(document_.duplicate_selected()); }

    ImGuiLayer imgui_;
    std::unique_ptr<SceneRenderer> scene_renderer_;
    Document document_;
    HierarchyPanel hierarchy_;
    InspectorPanel inspector_;
    ConsolePanel console_;
    ViewportPanel viewport_;
    FileBrowser file_browser_;

    Action asking_ = Action::None;     ///< The unsaved changes dialog is open for this.
    Action after_save_ = Action::None; ///< To do once the document was saved.
    bool reset_layout_ = false;
    bool should_close_ = false;
    std::array<ray::OffscreenView, 1> views_;
};

Result<ray::FrameInput> Studio::Impl::frame(ray::Extent extent, float seconds) {
    imgui_.begin_frame(extent, seconds);
    handle_shortcuts();
    draw_menu();
    draw_layout();
    hierarchy_.draw(document_);
    inspector_.draw(document_);
    console_.draw();
    const Status viewport = viewport_.draw(document_);
    draw_unsaved_dialog();
    draw_file_browser();
    if (!ImGui::IsAnyItemActive()) {
        document_.end_gesture();
    }
    const auto ui = imgui_.end_frame();
    if (!ui) {
        return ui.error();
    }
    NF_RETURN_IF_ERROR(viewport);

    ray::FrameInput input;
    input.extent = extent;
    input.ui = ui.value();
    if (const auto view = viewport_.view(scene_renderer_->collect(document_.scene()))) {
        views_[0] = *view;
        input.offscreen_views = views_;
    }
    return input;
}

Status Studio::Impl::open(const std::filesystem::path& path) {
    auto opened = Document::open(path);
    if (!opened) {
        return opened.error();
    }
    document_ = std::move(opened).value();
    log::info("studio", "Opened {}", display_path(path));
    return {};
}

std::string Studio::Impl::title() const {
    const std::string name =
        document_.path().empty() ? "Untitled" : display_path(document_.path().filename());
    return name + (document_.has_unsaved_changes() ? "*" : "") + " - NEXFORGE Studio";
}

void Studio::Impl::request(Action action) {
    if (document_.has_unsaved_changes()) {
        asking_ = action;
    } else {
        perform(action);
    }
}

void Studio::Impl::perform(Action action) {
    switch (action) {
    case Action::None:
        break;
    case Action::New:
        document_ = Document();
        break;
    case Action::Open:
        file_browser_.show(FileBrowser::Mode::Open, document_.path().empty()
                                                        ? suggested_path()
                                                        : document_.path().parent_path());
        break;
    case Action::Exit:
        should_close_ = true;
        break;
    }
}

std::filesystem::path Studio::Impl::suggested_path() const {
    if (!document_.path().empty()) {
        return document_.path();
    }
    if (const auto home = platform::home_directory()) {
        std::error_code error;
        const auto documents = home.value() / "Documents";
        return std::filesystem::is_directory(documents, error) ? documents : home.value();
    }
    std::error_code error;
    return std::filesystem::current_path(error);
}

void Studio::Impl::save() {
    if (document_.path().empty()) {
        save_as();
    } else {
        save_to(document_.path());
    }
}

void Studio::Impl::save_as() { file_browser_.show(FileBrowser::Mode::Save, suggested_path()); }

void Studio::Impl::save_to(const std::filesystem::path& path) {
    const Action next = std::exchange(after_save_, Action::None);
    if (const auto saved = document_.save(path); !saved) {
        report(saved); // Do not go on, since that would lose the changes.
        return;
    }
    log::info("studio", "Saved {}", display_path(path));
    perform(next);
}

void Studio::Impl::handle_shortcuts() {
    if (asking_ != Action::None || file_browser_.visible()) {
        return;
    }
    // Text fields handle Ctrl+Z and the like themselves while they are being edited.
    const auto pressed = [](ImGuiKeyChord chord, ImGuiInputFlags flags = 0) {
        return ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal | flags);
    };
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_N)) {
        request(Action::New);
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
        request(Action::Open);
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        save();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) {
        save_as();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        document_.undo();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_Repeat) ||
        pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        document_.redo();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
        duplicate_selected();
    }
    // Keys without Ctrl must not act while the user types text or numbers.
    if (!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            delete_selected();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
            hierarchy_.start_renaming(document_);
        }
        for (const auto& [key, tool] :
             {std::pair{ImGuiKey_Q, Tool::Select}, std::pair{ImGuiKey_W, Tool::Move},
              std::pair{ImGuiKey_E, Tool::Rotate}, std::pair{ImGuiKey_R, Tool::Scale}}) {
            if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(key, false)) {
                viewport_.set_tool(tool);
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            viewport_.focus_on(document_, document_.selection());
        }
    }
}

void Studio::Impl::draw_menu() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New", "Ctrl+N")) {
            request(Action::New);
        }
        if (ImGui::MenuItem("Open...", "Ctrl+O")) {
            request(Action::Open);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            save();
        }
        if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S")) {
            save_as();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) {
            request(Action::Exit);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        const auto history_item = [](const char* verb, const std::string& label,
                                     const char* shortcut) {
            // The part after ### keeps the item's identity when the text changes.
            const std::string text =
                std::string(verb) + (label.empty() ? "" : " " + label) + "###" + verb;
            return ImGui::MenuItem(text.c_str(), shortcut, false, !label.empty());
        };
        if (history_item("Undo", document_.undo_label(), "Ctrl+Z")) {
            document_.undo();
        }
        if (history_item("Redo", document_.redo_label(), "Ctrl+Y")) {
            document_.redo();
        }
        ImGui::Separator();
        const bool selected = document_.selection().valid();
        if (ImGui::MenuItem("Rename", "F2", false, selected)) {
            hierarchy_.start_renaming(document_);
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, selected)) {
            duplicate_selected();
        }
        if (ImGui::MenuItem("Delete", "Del", false, selected)) {
            delete_selected();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create")) {
        draw_create_menu(document_, {});
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Focus on selection", "F", false, document_.selection().valid())) {
            viewport_.focus_on(document_, document_.selection());
        }
        ImGui::MenuItem("Ground grid", nullptr, &viewport_.show_grid);
        if (ImGui::MenuItem("Reset panel layout")) {
            reset_layout_ = true;
        }
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void Studio::Impl::draw_layout() {
    const ImGuiID root = ImGui::GetID("panels");
    if (reset_layout_ || ImGui::DockBuilderGetNode(root) == nullptr) {
        reset_layout_ = false;
        ImGui::DockBuilderRemoveNode(root);
        ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(root, ImGui::GetMainViewport()->WorkSize);
        ImGuiID centre = root;
        const ImGuiID left =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.18F, nullptr, &centre);
        const ImGuiID right =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.28F, nullptr, &centre);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.25F, nullptr, &centre);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Console", bottom);
        ImGui::DockBuilderDockWindow("Viewport", centre);
        ImGui::DockBuilderFinish(root);
    }
    ImGui::DockSpaceOverViewport(root, ImGui::GetMainViewport());
}

void Studio::Impl::draw_unsaved_dialog() {
    constexpr const char* title = "Unsaved changes";
    if (asking_ != Action::None && !ImGui::IsPopupOpen(title)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    ImGui::TextUnformatted("Save the changes to this scene?");
    ImGui::TextDisabled("They are lost if you do not save them.");
    ImGui::Spacing();
    const ImVec2 size{ImGui::GetFontSize() * 7.0F, 0.0F};
    const auto answer = [this] {
        ImGui::CloseCurrentPopup();
        return std::exchange(asking_, Action::None);
    };
    if (ImGui::IsWindowAppearing()) {
        // So that Enter means Save, also for somebody who only used the mouse so far.
        ImGui::SetKeyboardFocusHere();
        ImGui::SetNavCursorVisible(true);
    }
    if (ImGui::Button("Save", size)) {
        after_save_ = answer();
        save();
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't save", size)) {
        const Action action = answer();
        // Otherwise opening another scene, and then cancelling that, would have
        // thrown the changes away. So Open keeps the document until it is replaced.
        perform(action);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", size) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        (void)answer();
    }
    ImGui::EndPopup();
}

void Studio::Impl::draw_file_browser() {
    if (!file_browser_.visible()) {
        return;
    }
    const auto file = file_browser_.draw();
    if (file) {
        if (file_browser_.mode() == FileBrowser::Mode::Save) {
            save_to(*file);
        } else {
            report(open(*file));
        }
    } else if (!file_browser_.visible()) {
        after_save_ = Action::None; // Cancelled, so what was to follow is cancelled too.
    }
}

Studio::Studio(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Studio::~Studio() = default;

Result<std::unique_ptr<Studio>> Studio::create(const StudioDesc& desc) {
    NF_VERIFY(desc.renderer != nullptr && desc.log != nullptr, "renderer and log are required");
    auto scene_renderer = SceneRenderer::create(*desc.renderer);
    if (!scene_renderer) {
        return scene_renderer.error();
    }
    return std::unique_ptr<Studio>(
        new Studio(std::make_unique<Impl>(desc, std::move(scene_renderer).value())));
}

void Studio::on_event(const platform::Event& event) { impl_->on_event(event); }
Result<ray::FrameInput> Studio::frame(ray::Extent extent, float seconds) {
    return impl_->frame(extent, seconds);
}
Document& Studio::document() { return impl_->document(); }
Status Studio::open(const std::filesystem::path& path) { return impl_->open(path); }
std::string Studio::title() const { return impl_->title(); }
bool Studio::should_close() const { return impl_->should_close(); }

} // namespace nf::editor
