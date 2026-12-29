// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/studio.hpp"

#include "file_browser.hpp"
#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/editor/recovery.hpp"
#include "nexforge/editor/settings.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/scene_physics/scene_player.hpp"
#include "panels/panels.hpp"
#include "start_screen.hpp"

#include <imgui.h>
// For arranging the panels the first time. ImGui has no public way to do that.
#include <imgui_internal.h>

#include <array>
#include <chrono>
#include <functional>
#include <optional>
#include <system_error>
#include <utility>

namespace nf::editor {

namespace {

/// Also brings the console to the front, which may be hidden behind the Files panel.
void report_visibly(const Status& status) {
    report(status);
    if (!status) {
        ImGui::SetWindowFocus("Console");
    }
}

} // namespace

class Studio::Impl {
  public:
    Impl(const StudioDesc& desc, std::unique_ptr<SceneRenderer> scene_renderer)
        : imgui_(*desc.renderer, desc.window, desc.layout_file, desc.scale),
          scene_renderer_(std::move(scene_renderer)), console_(desc.log),
          viewport_(*desc.renderer, scene_renderer_->models()),
          settings_folder_(desc.settings_folder), recovery_interval_(desc.recovery_interval),
          showing_start_(desc.start_screen) {
        if (settings_folder_.empty()) {
            return;
        }
        if (auto settings = Settings::load(settings_folder_ / "settings.json")) {
            settings_ = std::move(settings).value();
        } else {
            log::warning("studio", "The settings could not be read: {}", settings.error().message);
        }
        recovery_.emplace(settings_folder_ / "recovery", platform::process_id(),
                          platform::process_running);
        found_ = recovery_->find();
    }
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl() {
        if (!recovery_) {
            return;
        }
        if (should_close_) {
            recovery_->clear();
        } else {
            // Something went wrong, for example with the graphics driver.
            report(recovery_->update(document_, project_folder()));
        }
    }

    void on_event(const platform::Event& event) {
        if (std::holds_alternative<platform::CloseRequested>(event)) {
            request([this] { should_close_ = true; });
        } else {
            imgui_.on_event(event);
        }
    }

    [[nodiscard]] Result<ray::FrameInput> frame(ray::Extent extent, float seconds);
    [[nodiscard]] Status open(const std::filesystem::path& path);
    [[nodiscard]] std::string title() const;

    [[nodiscard]] Document& document() { return document_; }
    [[nodiscard]] bool should_close() const { return should_close_; }
    [[nodiscard]] bool animating() const { return viewport_.flying() || (player_ && !paused_); }
    [[nodiscard]] bool playing() const { return player_ != nullptr; }
    [[nodiscard]] const scene::Scene& shown_scene() const {
        return player_ ? player_->scene() : document_.scene();
    }
    [[nodiscard]] const project::Project* project() const {
        return project_ ? &*project_ : nullptr;
    }

  private:
    using Action = std::function<void()>;

    /// Does something that gives up the current document, after asking about unsaved
    /// changes if there are any.
    void request(Action action);
    void new_scene() { replace_document(Document()); }
    void replace_document(Document document) {
        stop();
        document_ = std::move(document);
    }
    /// Starts playing, or stops.
    void toggle_play();
    void stop() {
        player_.reset();
        paused_ = false;
    }
    void draw_play_buttons();
    void show_open_dialog();
    void show_start_screen();
    [[nodiscard]] Status open_scene(const std::filesystem::path& path);
    [[nodiscard]] Status open_project(const std::filesystem::path& path);
    [[nodiscard]] Status create_project(const std::filesystem::path& folder,
                                        const std::string& name);
    void use_project(project::Project project);
    [[nodiscard]] std::filesystem::path project_folder() const {
        return project_ ? project_->folder() : std::filesystem::path();
    }
    void save_settings();
    /// Notices files that were changed, moved or renamed outside of Studio.
    void update_assets(float seconds);
    void close_project();
    /// Puts a model from the project into the scene, standing on `place`.
    [[nodiscard]] Status add_model(const std::filesystem::path& file, Vec3 place);
    /// Copies a model into the project, and puts it into the scene.
    [[nodiscard]] Status import_model(const std::filesystem::path& file);
    void show_import_dialog();
    void update_recovery(float seconds);
    void recover(const Recovery::Found& found);
    void draw_start_screen();
    void draw_files();
    void draw_recovery_dialog();
    void save();
    void save_as();
    void save_to(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path suggested_path() const;

    /// Returns whether keys without Ctrl are free to move the camera.
    [[nodiscard]] bool handle_shortcuts();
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
    FilesPanel files_;
    FileBrowser file_browser_;
    StartScreen start_screen_;

    std::unique_ptr<ScenePlayer> player_; ///< Null when not playing.
    bool paused_ = false;

    std::filesystem::path settings_folder_;
    Settings settings_;
    std::optional<project::Project> project_;
    std::optional<project::AssetLibrary> assets_; ///< Of the project.
    float seconds_since_scan_ = 0.0F;
    std::filesystem::path last_import_folder_;
    std::optional<Recovery> recovery_;
    std::vector<Recovery::Found> found_; ///< Left behind by a crash. Asked about first.
    float recovery_interval_;
    float seconds_since_copy_ = 0.0F;
    bool showing_start_;

    Action asking_;     ///< The unsaved changes dialog is open for this.
    Action after_save_; ///< To do once the document was saved.
    bool reset_layout_ = false;
    bool should_close_ = false;
    std::array<ray::OffscreenView, 1> views_;
};

Result<ray::FrameInput> Studio::Impl::frame(ray::Extent extent, float seconds) {
    imgui_.begin_frame(extent, seconds);
    Status viewport;
    if (showing_start_) {
        draw_start_screen();
    } else {
        const bool free_keyboard = handle_shortcuts();
        viewport_.fly(free_keyboard);
        draw_menu();
        draw_layout();
        if (player_ && !paused_) {
            player_->advance(seconds);
        }
        // While playing, changes would seem to be lost or would come at the wrong time.
        ImGui::BeginDisabled(playing());
        hierarchy_.draw(document_);
        update_assets(seconds);
        inspector_.draw(document_, {scene_renderer_->models(), assets_ ? &*assets_ : nullptr});
        ImGui::EndDisabled();
        console_.draw();
        draw_files();
        viewport = viewport_.draw(document_, playing());
        if (const auto drop = viewport_.take_drop()) {
            report_visibly(add_model(drop->file, drop->place));
        }
        draw_file_browser();
    }
    draw_unsaved_dialog();
    draw_recovery_dialog();
    if (!ImGui::IsAnyItemActive()) {
        document_.end_gesture();
    }
    update_recovery(seconds);
    const auto ui = imgui_.end_frame();
    if (!ui) {
        return ui.error();
    }
    NF_RETURN_IF_ERROR(viewport);

    ray::FrameInput input;
    input.extent = extent;
    input.ui = ui.value();
    if (showing_start_) {
        return input;
    }
    if (const auto view = viewport_.view(scene_renderer_->collect(shown_scene()))) {
        views_[0] = *view;
        input.offscreen_views = views_;
    }
    return input;
}

Status Studio::Impl::open(const std::filesystem::path& path) {
    std::error_code error;
    if (std::filesystem::is_directory(path, error) || path.extension() == ".nexforge") {
        return open_project(path);
    }
    return open_scene(path);
}

Status Studio::Impl::open_scene(const std::filesystem::path& path) {
    auto opened = Document::open(path);
    if (!opened) {
        return opened.error();
    }
    replace_document(std::move(opened).value());
    showing_start_ = false;
    log::info("studio", "Opened {}", display_path(path));
    // A scene brings its project along, for example when it was opened from outside.
    const auto folder = project::Project::find_folder(path);
    if (folder && *folder != project_folder()) {
        auto project = project::Project::open(*folder);
        if (!project) {
            report(project.error()); // The scene itself is fine.
        } else {
            use_project(std::move(project).value());
        }
    }
    return {};
}

Status Studio::Impl::open_project(const std::filesystem::path& path) {
    auto opened = project::Project::open(path);
    if (!opened) {
        return opened.error();
    }
    use_project(std::move(opened).value());
    replace_document(Document());
    showing_start_ = false;
    const auto scene = project_->resolve(project_->start_scene());
    if (!scene) {
        return scene.error();
    }
    if (const auto start = open_scene(scene.value()); !start) {
        // The project can still be used, and another scene opened.
        log::warning("studio", "The start scene cannot be opened: {}", start.error().message);
    }
    return {};
}

Status Studio::Impl::create_project(const std::filesystem::path& folder, const std::string& name) {
    auto created = project::Project::create(folder, name);
    if (!created) {
        return created.error();
    }
    const auto scene = created.value().resolve(created.value().start_scene());
    if (!scene) {
        return scene.error();
    }
    Document document;
    NF_RETURN_IF_ERROR(document.save(scene.value()));
    replace_document(std::move(document));
    use_project(std::move(created).value());
    showing_start_ = false;
    return {};
}

void Studio::Impl::use_project(project::Project project) {
    log::info("studio", "Project {} in {}", project.name(), display_path(project.folder()));
    project_ = std::move(project);
    assets_.emplace(project_->folder());
    scene_renderer_->models().set_finder([this](AssetId id) { return assets_->find(id); });
    settings_.add_recent(project_->folder());
    save_settings();
    files_.refresh();
}

void Studio::Impl::close_project() {
    scene_renderer_->models().set_finder(nullptr);
    assets_.reset();
    project_.reset();
}

void Studio::Impl::update_assets(float seconds) {
    seconds_since_scan_ += seconds;
    if (assets_ && seconds_since_scan_ >= 2.0F && !ImGui::IsAnyItemActive()) {
        seconds_since_scan_ = 0.0F;
        assets_->scan();
        scene_renderer_->models().refresh();
    }
}

void Studio::Impl::toggle_play() {
    if (player_) {
        stop();
        return;
    }
    auto player = ScenePlayer::create(document_.scene(), [this](AssetId id) {
        const ModelCache::Model* model = scene_renderer_->models().get(id);
        return model != nullptr ? &model->data : nullptr;
    });
    if (!player) {
        report_visibly(player.error());
        return;
    }
    player_ = std::move(player).value();
    for (const std::string& warning : player_->warnings()) {
        log::warning("play", "{}", warning);
    }
    if (player_->moving_count() == 0) {
        log::info("play", "Nothing moves in this scene. Select an object and set Physics to "
                          "Moving.");
    }
}

void Studio::Impl::draw_play_buttons() {
    const ImGuiStyle& style = ImGui::GetStyle();
    const char* play = player_ ? "Stop  F5###play" : "Play  F5###play";
    const char* pause = paused_ ? "Continue  F6###pause" : "Pause  F6###pause";
    const float width = ImGui::CalcTextSize("Play  F5Pause  F6Step  F7").x +
                        style.FramePadding.x * 6.0F + style.ItemSpacing.x * 2.0F;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + style.ItemSpacing.x * 2.0F,
                                  (ImGui::GetWindowWidth() - width) * 0.5F));
    if (player_) {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(70, 140, 50, 255));
    }
    const bool toggled = ImGui::SmallButton(play);
    if (player_) {
        ImGui::PopStyleColor();
    }
    ImGui::BeginDisabled(!player_);
    if (ImGui::SmallButton(pause)) {
        paused_ = !paused_;
    }
    ImGui::BeginDisabled(!paused_);
    if (ImGui::SmallButton("Step  F7")) {
        player_->step();
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (toggled) {
        toggle_play();
    }
    if (player_) {
        ImGui::TextDisabled("%.1f s", player_->time());
    }
}

Status Studio::Impl::add_model(const std::filesystem::path& file, Vec3 place) {
    if (player_) {
        return make_error(ErrorCode::InvalidArgument, "Stop playing before you add a model.");
    }
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Models need a project. See File > Projects.");
    }
    const auto id = assets_->id_of(file);
    if (!id) {
        return id.error();
    }
    ModelCache& models = scene_renderer_->models();
    models.refresh();
    const ModelCache::Model* model = models.get(id.value());
    if (model == nullptr) {
        return make_error(ErrorCode::InvalidArgument, "{}", models.problem(id.value()));
    }
    scene::Components components;
    components.model = scene::ModelComponent{id.value()};
    components.body = scene::BodyComponent{};
    place.y -= model->data.bounds.min.y;
    const auto created = document_.create(display_path(file.stem()), components, {},
                                          {place, {}, {1.0F, 1.0F, 1.0F}});
    return created ? Status() : created.error();
}

Status Studio::Impl::import_model(const std::filesystem::path& file) {
    if (player_) {
        return make_error(ErrorCode::InvalidArgument, "Stop playing before you add a model.");
    }
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Models need a project. See File > Projects.");
    }
    // Look first, so that nothing useless ends up in the project.
    if (const auto readable = model::load_model(file); !readable) {
        return readable.error();
    }
    const auto copy = assets_->import(file);
    if (!copy) {
        return copy.error();
    }
    log::info("studio", "Imported {}", display_path(copy.value().filename()));
    files_.show(copy.value().parent_path());
    return add_model(copy.value(), viewport_.middle(document_.scene()));
}

void Studio::Impl::show_import_dialog() {
    std::error_code error;
    if (last_import_folder_.empty()) {
        if (const auto home = platform::home_directory()) {
            const auto downloads = home.value() / "Downloads";
            last_import_folder_ =
                std::filesystem::is_directory(downloads, error) ? downloads : home.value();
        }
    }
    file_browser_.show(FileBrowser::Mode::Model, last_import_folder_);
}

void Studio::Impl::save_settings() {
    if (!settings_folder_.empty()) {
        report(settings_.save(settings_folder_ / "settings.json"));
    }
}

void Studio::Impl::show_start_screen() {
    close_project();
    replace_document(Document());
    showing_start_ = true;
}

void Studio::Impl::draw_start_screen() {
    bool settings_changed = false;
    const auto choice = start_screen_.draw(settings_, settings_changed);
    if (settings_changed) {
        save_settings();
    }
    if (!choice) {
        return;
    }
    using Kind = StartScreen::Choice::Kind;
    if (choice->kind == Kind::WithoutProject) {
        showing_start_ = false;
        return;
    }
    const Status status = choice->kind == Kind::Create
                              ? create_project(choice->folder, choice->name)
                              : open_project(choice->folder);
    if (!status) {
        report(status);
        start_screen_.set_problem(status.error().message);
    }
}

void Studio::Impl::draw_files() {
    // Somebody whose saved layout is from before this panel gets it next to the console.
    if (const ImGuiWindow* console = ImGui::FindWindowByName("Console");
        console != nullptr && console->DockId != 0) {
        ImGui::SetNextWindowDockID(console->DockId, ImGuiCond_FirstUseEver);
    }
    const auto wanted = files_.draw(project());
    if (!wanted) {
        return;
    }
    if (wanted->kind == FilesPanel::Request::Kind::ImportModel) {
        show_import_dialog();
    } else if (wanted->kind == FilesPanel::Request::Kind::AddModel) {
        report_visibly(add_model(wanted->file, viewport_.middle(document_.scene())));
    } else if (wanted->kind == FilesPanel::Request::Kind::OpenScene) {
        request([this, file = wanted->file] { report(open_scene(file)); });
    } else if (const auto inner = project_->inner_path(wanted->file)) {
        project::Project changed = *project_;
        Status status = changed.set_start_scene(*inner);
        if (status) {
            status = changed.save();
        }
        report(status);
        if (status) {
            project_ = std::move(changed);
        }
    }
}

void Studio::Impl::update_recovery(float seconds) {
    if (!recovery_) {
        return;
    }
    seconds_since_copy_ += seconds;
    if (!document_.has_unsaved_changes()) {
        recovery_->clear();
        seconds_since_copy_ = 0.0F;
    } else if (seconds_since_copy_ >= recovery_interval_ && !ImGui::IsAnyItemActive()) {
        seconds_since_copy_ = 0.0F;
        if (const auto copied = recovery_->update(document_, project_folder()); !copied) {
            log::warning("studio", "No recovery copy was made: {}", copied.error().message);
        }
    }
}

void Studio::Impl::recover(const Recovery::Found& found) {
    auto document = Document::recover(found.copy, found.original);
    if (!document) {
        report(document.error());
        return;
    }
    if (!found.project.empty()) {
        if (auto project = project::Project::open(found.project)) {
            use_project(std::move(project).value());
        }
    }
    replace_document(std::move(document).value());
    showing_start_ = false;
    // Make our own copy before giving up the old one.
    if (const auto copied = recovery_->update(document_, project_folder())) {
        recovery_->discard(found);
    } else {
        report(copied);
    }
    log::info("studio", "Recovered unsaved changes. Save the scene to keep them.");
}

void Studio::Impl::draw_recovery_dialog() {
    constexpr const char* title = "Unsaved changes were found";
    if (!found_.empty() && !ImGui::IsPopupOpen(title)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    ImGui::TextUnformatted("Studio did not close normally the last time.");
    ImGui::Spacing();
    std::optional<std::size_t> done;
    bool finished = false;
    for (std::size_t i = 0; i < found_.size(); ++i) {
        const Recovery::Found& found = found_[i];
        ImGui::PushID(static_cast<int>(i));
        std::error_code error;
        const auto written = std::filesystem::last_write_time(found.copy, error);
        const auto age = std::chrono::duration_cast<std::chrono::minutes>(
            std::filesystem::file_time_type::clock::now() - written);
        const std::string name = found.original.empty() ? "A scene that was never saved"
                                                        : display_path(found.original.filename());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted((error || age.count() < 1
                                    ? name + ", from less than a minute ago"
                                    : std::format("{}, from {} minutes ago", name, age.count()))
                                   .c_str());
        if (ImGui::IsWindowAppearing() && i == 0) {
            ImGui::SetKeyboardFocusHere();
            ImGui::SetNavCursorVisible(true);
        }
        if (ImGui::Button("Recover")) {
            recover(found);
            done = i;
            finished = true; // Others are offered at the next start.
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            recovery_->discard(found);
            done = i;
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    if (done) {
        found_.erase(found_.begin() + static_cast<std::ptrdiff_t>(*done));
    }
    if (ImGui::Button("Decide later") || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || finished) {
        found_.clear();
    }
    if (found_.empty()) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::string Studio::Impl::title() const {
    if (showing_start_) {
        return "NEXFORGE Studio";
    }
    const std::string name =
        document_.path().empty() ? "Untitled" : display_path(document_.path().filename());
    return name + (document_.has_unsaved_changes() ? "*" : "") +
           (project_ ? " - " + project_->name() : "") + " - NEXFORGE Studio";
}

void Studio::Impl::request(Action action) {
    if (document_.has_unsaved_changes()) {
        asking_ = std::move(action);
    } else {
        action();
    }
}

void Studio::Impl::show_open_dialog() {
    file_browser_.show(FileBrowser::Mode::Open, document_.path().empty()
                                                    ? suggested_path()
                                                    : document_.path().parent_path());
}

std::filesystem::path Studio::Impl::suggested_path() const {
    if (!document_.path().empty()) {
        return document_.path();
    }
    if (project_) {
        return project_->scenes_folder();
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
    const Action next = std::exchange(after_save_, nullptr);
    if (const auto saved = document_.save(path); !saved) {
        report(saved); // Do not go on, since that would lose the changes.
        return;
    }
    log::info("studio", "Saved {}", display_path(path));
    files_.refresh();
    if (next) {
        next();
    }
}

bool Studio::Impl::handle_shortcuts() {
    if (asking_ || file_browser_.visible() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        return false;
    }
    // Text fields handle Ctrl+Z and the like themselves while they are being edited.
    const auto pressed = [](ImGuiKeyChord chord, ImGuiInputFlags flags = 0) {
        return ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal | flags);
    };
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_N)) {
        request([this] { new_scene(); });
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
        request([this] { show_open_dialog(); });
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        save();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) {
        save_as();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        toggle_play();
    }
    if (player_) {
        if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) {
            paused_ = !paused_;
        }
        if (paused_ && ImGui::IsKeyPressed(ImGuiKey_F7)) {
            player_->step();
        }
        return !ImGui::GetIO().WantTextInput; // The rest changes the scene.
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
    const bool typing = ImGui::GetIO().WantTextInput;
    if (!typing && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            delete_selected();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
            hierarchy_.start_renaming(document_);
        }
        for (const auto& [key, tool] :
             {std::pair{ImGuiKey_1, Tool::Select}, std::pair{ImGuiKey_2, Tool::Move},
              std::pair{ImGuiKey_3, Tool::Rotate}, std::pair{ImGuiKey_4, Tool::Scale}}) {
            if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(key, false)) {
                viewport_.set_tool(tool);
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            viewport_.focus_on(document_, document_.selection());
        }
    }
    return !typing;
}

void Studio::Impl::draw_menu() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New", "Ctrl+N")) {
            request([this] { new_scene(); });
        }
        if (ImGui::MenuItem("Open...", "Ctrl+O")) {
            request([this] { show_open_dialog(); });
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            save();
        }
        if (ImGui::MenuItem("Save as...", "Ctrl+Shift+S")) {
            save_as();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Projects...")) {
            request([this] { show_start_screen(); });
        }
        if (ImGui::MenuItem("Exit")) {
            request([this] { should_close_ = true; });
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        const auto history_item = [enabled = !player_](const char* verb, const std::string& label,
                                                       const char* shortcut) {
            // The part after ### keeps the item's identity when the text changes.
            const std::string text =
                std::string(verb) + (label.empty() ? "" : " " + label) + "###" + verb;
            return ImGui::MenuItem(text.c_str(), shortcut, false, enabled && !label.empty());
        };
        if (history_item("Undo", document_.undo_label(), "Ctrl+Z")) {
            document_.undo();
        }
        if (history_item("Redo", document_.redo_label(), "Ctrl+Y")) {
            document_.redo();
        }
        ImGui::Separator();
        const bool selected = !player_ && document_.selection().valid();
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
    if (ImGui::BeginMenu("Create", !player_)) {
        if (auto chosen = draw_create_items()) {
            editor::create(document_, std::move(*chosen), {});
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Import model...", nullptr, false, assets_.has_value())) {
            show_import_dialog();
        }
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
    draw_play_buttons();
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
        ImGui::DockBuilderDockWindow("Files", bottom);
        ImGui::DockBuilderDockWindow("Console", bottom);
        ImGui::DockBuilderDockWindow("Viewport", centre);
        ImGui::DockBuilderFinish(root);
    }
    ImGui::DockSpaceOverViewport(root, ImGui::GetMainViewport());
}

void Studio::Impl::draw_unsaved_dialog() {
    constexpr const char* title = "Unsaved changes";
    if (asking_ && !ImGui::IsPopupOpen(title)) {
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
        return std::exchange(asking_, nullptr);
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
        // Open keeps the document until another one was chosen, so cancelling that
        // does not lose the changes after all.
        action();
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
        } else if (file_browser_.mode() == FileBrowser::Mode::Model) {
            last_import_folder_ = file->parent_path();
            report_visibly(import_model(*file));
        } else {
            report(open_scene(*file));
        }
    } else if (!file_browser_.visible()) {
        after_save_ = nullptr; // Cancelled, so what was to follow is cancelled too.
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
bool Studio::animating() const { return impl_->animating(); }
bool Studio::playing() const { return impl_->playing(); }
const scene::Scene& Studio::shown_scene() const { return impl_->shown_scene(); }
const project::Project* Studio::project() const { return impl_->project(); }

} // namespace nf::editor
