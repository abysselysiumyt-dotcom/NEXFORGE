// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/studio.hpp"

#include "file_browser.hpp"
#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/editor/frame_history.hpp"
#include "nexforge/editor/recovery.hpp"
#include "nexforge/editor/settings.hpp"
#include "nexforge/material/material_file.hpp"
#include "nexforge/material/templates.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/project/file_actions.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene_physics/scene_player.hpp"
#include "panels/effects_panel.hpp"
#include "panels/files_panel.hpp"
#include "panels/materials_panel.hpp"
#include "panels/panels.hpp"
#include "panels/performance_panel.hpp"
#include "panels/rig_panel.hpp"
#include "panels/timeline_panel.hpp"
#include "start_screen.hpp"
#include "ui/logo.hpp"
#include "ui/widgets.hpp"
#include "workspace.hpp"

#include <imgui.h>
// For arranging the panels the first time. ImGui has no public way to do that.
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <string_view>
#include <system_error>
#include <utility>

namespace nf::editor {

namespace {

using Clock = std::chrono::steady_clock;

float milliseconds_since(Clock::time_point start) {
    return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

/// How one first looks at an effect that is opened.
const scene::OrbitCamera effect_view{{0.0F, 0.9F, 0.0F}, 5.0F, radians(25.0F), radians(8.0F)};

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
    Impl(const StudioDesc& desc, std::unique_ptr<SceneRenderer> scene_renderer,
         std::unique_ptr<EffectPreviews> previews)
        : imgui_(*desc.renderer, desc.window, desc.layout_file, desc.scale),
          scene_renderer_(std::move(scene_renderer)), previews_(std::move(previews)),
          console_(desc.log), viewport_(*desc.renderer, scene_renderer_->models()),
          renderer_(*desc.renderer), materials_(*desc.renderer), layout_file_(desc.layout_file),
          settings_folder_(desc.settings_folder), recovery_interval_(desc.recovery_interval),
          showing_start_(desc.start_screen) {
        switch (desc.renderer->gpu().type) {
        case ray::GpuType::Discrete:
            viewport_.quality = PictureQuality::Best;
            break;
        case ray::GpuType::Software:
            viewport_.quality = PictureQuality::Fast;
            break;
        default:
            viewport_.quality = PictureQuality::Smooth;
            break;
        }
        viewport_.quality = desc.quality.value_or(viewport_.quality);
        known_quality_ = viewport_.quality;
        if (settings_folder_.empty()) {
            return;
        }
        if (auto settings = Settings::load(settings_folder_ / "settings.json")) {
            settings_ = std::move(settings).value();
            viewport_.quality = settings_.quality.value_or(viewport_.quality);
            known_quality_ = viewport_.quality;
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
    [[nodiscard]] Document& edited_document() { return doc(); }
    [[nodiscard]] bool should_close() const { return should_close_; }
    [[nodiscard]] bool animating() const {
        return viewport_.flying() || (player_ && !paused_) || timeline_.previewing() ||
               materials_.pending() || test_.running() || (previews_->busy() && !showing_start_) ||
               (effects_running_ && !showing_start_) || (performance_.visible() && !showing_start_);
    }
    [[nodiscard]] bool playing() const { return player_ != nullptr; }
    [[nodiscard]] const scene::Scene& shown_scene() const {
        return player_ ? player_->scene() : doc().scene();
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
        viewport_.stop_modeling(document_);
        document_ = std::move(document);
    }
    /// Starts playing, or stops.
    void toggle_play();
    void stop() {
        timeline_.stop_preview();
        player_.reset();
        paused_ = false;
    }
    void draw_play_buttons();
    void draw_quick_buttons();
    void draw_status_bar();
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
    /// Lowers the quality of the picture if this computer is too slow for it, unless the user
    /// has chosen it.
    void watch_speed(float seconds);
    /// Notes how long the last frame took.
    void measure(float seconds);
    void draw_performance();
    void bring_to_front(const char* panel) {
        wanted_panel_ = panel;
        wanted_frames_ = 3;
    }
    void show_performance() {
        next_workspace_ = Workspace::Scene;
        bring_to_front("Performance");
    }
    /// What the corner of the viewport says.
    [[nodiscard]] std::vector<std::string> statistics() const;
    /// Shows the panels for another kind of work.
    void enter(Workspace workspace);
    void draw_workspace_tabs();
    [[nodiscard]] bool working_on(std::initializer_list<Workspace> any) const {
        return std::ranges::find(any, workspace_) != any.end();
    }
    void start_test();
    void end_test();
    /// Moves the camera for the speed test, and changes the quality when it is time to.
    void advance_test();
    /// Notices files that were changed, moved or renamed outside of Studio.
    void update_assets(float seconds);
    void close_project();
    /// Puts a model from the project into the scene, standing on `place`.
    [[nodiscard]] Status add_model(const std::filesystem::path& file, Vec3 place);
    /// Copies a model into the project, and puts it into the scene.
    [[nodiscard]] Status import_model(const std::filesystem::path& file);
    void show_import_dialog(FileBrowser::Mode mode = FileBrowser::Mode::Model);
    /// The folder that is shown, unless that is the whole project.
    [[nodiscard]] std::filesystem::path import_folder() const {
        return project_ && files_.folder() != project_->folder() &&
                       project::is_within(files_.folder(), project_->folder())
                   ? files_.folder()
                   : std::filesystem::path{};
    }
    /// Gives a picture of the project to the particles of an entity.
    [[nodiscard]] Status use_picture(scene::EntityId entity, const std::filesystem::path& file);
    /// Copies it into the project first.
    [[nodiscard]] Status import_picture(const std::filesystem::path& file);
    /// Where the effects of the project are. Empty without a project.
    [[nodiscard]] std::filesystem::path effects_folder() const {
        return project_ ? project_->folder() / "effects" : std::filesystem::path{};
    }
    [[nodiscard]] Status add_effect(const EffectSource& source, Vec3 place);
    [[nodiscard]] Status save_effect(const std::string& name);

    /// An effect that is a file and open in its tab. It is saved by itself, like a material.
    struct EffectFile {
        Document document;
        std::filesystem::path path;
        AssetId id;
        std::uint64_t version = 0; ///< Of the file, to notice when something else changes it.
        std::uint64_t seen = 0;    ///< The revision in the last frame.
        float rest = 0.0F;         ///< For how long nothing has changed, in seconds.
    };
    [[nodiscard]] bool editing_effect() const {
        return effect_ && workspace_ == Workspace::Effects && !player_;
    }
    /// What the panels work on: the scene, or the open effect in its tab.
    [[nodiscard]] Document& doc() { return editing_effect() ? effect_->document : document_; }
    [[nodiscard]] const Document& doc() const {
        return editing_effect() ? effect_->document : document_;
    }
    /// Makes a file, from a template or plain. Returns its path.
    [[nodiscard]] Result<std::filesystem::path> new_effect_file(const std::filesystem::path& folder,
                                                                const EffectSource& from);
    /// Shows it in its tab.
    [[nodiscard]] Status open_effect(const std::filesystem::path& file);
    [[nodiscard]] Status save_effect_file();
    /// Saves it first.
    void close_effect();
    void update_effect(float seconds);
    /// Each document has a place of its own for the camera.
    void follow_document();
    [[nodiscard]] Status unpack_effect(scene::EntityId entity, const std::filesystem::path& file);

    /// Files were made, moved or deleted.
    void files_changed();
    [[nodiscard]] Status move_files(const std::vector<std::filesystem::path>& files,
                                    const std::filesystem::path& folder);
    [[nodiscard]] Status move_file(const std::filesystem::path& from,
                                   const std::filesystem::path& to);
    [[nodiscard]] Status delete_files(const std::vector<std::filesystem::path>& files);
    [[nodiscard]] Result<std::filesystem::path>
    new_material_file(const std::filesystem::path& folder, std::size_t number);
    [[nodiscard]] Status do_with_files(const FilesPanel::Request& wanted);
    void draw_effects();
    /// Makes a material from a template and opens it. Gives it to an entity, if there is one.
    [[nodiscard]] Status new_material(std::size_t number, scene::EntityId entity);
    /// Shows it in its tab.
    [[nodiscard]] Status open_material(const std::filesystem::path& file);
    /// Without an ID, the entity gets its own colour again.
    [[nodiscard]] Status use_material(scene::EntityId entity, std::optional<AssetId> material);
    [[nodiscard]] Status use_material(scene::EntityId entity, const std::filesystem::path& file);
    [[nodiscard]] Status rename_material(const std::string& name);
    void draw_materials();
    void handle_wishes();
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
    void delete_selected() { report(doc().destroy_selected()); }
    void duplicate_selected() { report(doc().duplicate_selected()); }

    ImGuiLayer imgui_;
    std::unique_ptr<SceneRenderer> scene_renderer_;
    std::unique_ptr<EffectPreviews> previews_;
    Document document_;
    HierarchyPanel hierarchy_;
    ModuleStack modules_;
    InspectorPanel inspector_{modules_};
    ConsolePanel console_;
    ViewportPanel viewport_;
    ray::Renderer& renderer_;
    TimelinePanel timeline_;
    PerformancePanel performance_;
    FilesPanel files_;
    EffectsPanel effects_;
    EmittersPanel emitters_;
    MaterialsPanel materials_;
    RigPanel rig_;
    scene::EntityId picture_for_;   ///< Gets the picture that is being imported.
    bool picture_for_node_ = false; ///< Or the selected nodes of a material do.
    FileBrowser file_browser_;
    StartScreen start_screen_;

    std::unique_ptr<ScenePlayer> player_; ///< Null when not playing.
    bool paused_ = false;
    double effect_time_ = 0.0; ///< Of effects that run while nothing plays.
    bool effects_running_ = false;
    std::optional<EffectFile> effect_;
    bool effect_shown_ = false; ///< Whether the camera belongs to the open effect.
    /// The cameras of what is not shown.
    scene::OrbitCamera scene_camera_ = effect_view;
    scene::OrbitCamera effect_camera_ = effect_view;
    float smooth_seconds_ = 1.0F / 60.0F; ///< For the frame rate.
    FrameHistory history_;
    FrameSample measured_;  ///< Of the last frame, for the processor.
    bool followed_ = false; ///< This frame came right after the last one, without a rest.
    SpeedTest test_;
    std::size_t tested_ = 0; ///< The number of the quality that is set for the test.
    /// To go back to after the test.
    std::optional<std::pair<scene::OrbitCamera, PictureQuality>> before_test_;

    Workspace workspace_ = Workspace::Scene;
    std::optional<Workspace> next_workspace_; ///< From the next frame on.
    std::array<std::string, workspaces.size()> layouts_;
    std::filesystem::path layout_file_;
    const char* wanted_panel_ = nullptr; ///< To bring to the front once it is there.
    int wanted_frames_ = 0;              ///< For how long. Panels that appear push to the front.
    std::array<const char*, workspaces.size()> front_panels_{}; ///< When a workspace was left.
    bool show_statistics_ = true;

    std::filesystem::path settings_folder_;
    Settings settings_;
    float slow_seconds_ = 0.0F;                             ///< For how long it has been slow.
    PictureQuality known_quality_ = PictureQuality::Smooth; ///< To notice when it changes.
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
    std::vector<ray::OffscreenView> views_;
};

void Studio::Impl::measure(float seconds) {
    if (!std::exchange(followed_, animating())) {
        return; // It was a rest, which says nothing about speed.
    }
    FrameSample sample = measured_;
    sample.interval = seconds * 1000.0F;
    // The graphics card is one or two frames behind. That does not matter for an average.
    if (const auto& report = renderer_.report()) {
        sample[Stage::Prepare] = report->prepare_time;
        if (report->gpu_parts) {
            sample.gpu_measured = true;
            static_assert(cpu_stage_count + ray::gpu_part_count == stage_count);
            std::ranges::copy(*report->gpu_parts, sample.stages.begin() + cpu_stage_count);
        }
    }
    history_.add(sample);
    if (test_.running()) {
        const ray::Extent size = viewport_.drawn_extent();
        test_.add(sample, size.width, size.height);
        advance_test();
    }
}

void Studio::Impl::start_test() {
    before_test_.emplace(viewport_.camera(), viewport_.quality);
    test_.start({"Fast", "Smooth", "Best (4K)"});
    tested_ = 0;
    viewport_.quality = known_quality_ = PictureQuality::Fast;
}

void Studio::Impl::end_test() {
    if (const auto before = std::exchange(before_test_, std::nullopt)) {
        viewport_.set_camera(before->first);
        viewport_.quality = known_quality_ = before->second;
    }
}

void Studio::Impl::advance_test() {
    if (!test_.running()) {
        end_test();
        // The log file keeps them as well. One message per line, as everywhere.
        const std::string text =
            describe(test_.runs(), gather_facts(renderer_, shown_scene().size()));
        for (const auto line : std::views::split(text, '\n')) {
            if (!line.empty()) {
                log::info("speed", "{}", std::string_view(line.begin(), line.end()));
            }
        }
        log::info("speed", "The speed test is done");
        return;
    }
    if (test_.current() != tested_) {
        // Only once, because a quality that needs too much memory lowers itself again.
        tested_ = test_.current();
        viewport_.quality = known_quality_ = static_cast<PictureQuality>(tested_);
    }
    scene::OrbitCamera camera = before_test_->first;
    camera.orbit(test_.progress() * 3.0F * radians(360.0F), 0.0F);
    viewport_.set_camera(camera);
}

void Studio::Impl::draw_performance() {
    if (const ImGuiWindow* console = ImGui::FindWindowByName("Console");
        console != nullptr && console->DockId != 0) {
        ImGui::SetNextWindowDockID(console->DockId, ImGuiCond_FirstUseEver);
    }
    const ComputerFacts facts = gather_facts(renderer_, shown_scene().size());
    using Request = PerformancePanel::Request;
    const Request request = performance_.draw(history_, test_, facts, viewport_.shown());
    if (request == Request::StartTest) {
        start_test();
    } else if (request == Request::CancelTest) {
        test_.cancel();
        end_test();
    }
}

std::vector<std::string> Studio::Impl::statistics() const {
    const FrameSummary now = history_.recent(30);
    if (now.frames == 0) {
        return {"Resting"};
    }
    // At rest, few pictures are drawn. Their number would look like a problem.
    std::vector<std::string> lines{animating() ? std::format("{:.0f} fps", now.per_second())
                                               : "Resting"};
    lines.push_back(std::format("CPU  {:.1f} ms", now.average.cpu()));
    if (now.average.gpu_measured) {
        lines.push_back(std::format("GPU  {:.1f} ms", now.average.gpu()));
    }
    if (const auto& report = renderer_.report()) {
        lines.push_back(std::format("{} triangles", report->triangles));
        lines.push_back(std::format("{} draw calls", report->draw_calls));
    }
    lines.push_back(std::format("{} MB used", renderer_.stats().memory_bytes / (1024 * 1024)));
    return lines;
}

void Studio::Impl::enter(Workspace workspace) {
    if (workspace == workspace_) {
        return;
    }
    const auto number = [](Workspace of) { return static_cast<std::size_t>(of); };
    layouts_.at(number(workspace_)) = imgui_.layout();
    for (const char* panel : {"Project", "Timeline", "Console", "Performance", "Nex Particles"}) {
        const ImGuiWindow* window = ImGui::FindWindowByName(panel);
        if (window != nullptr && window->DockTabIsVisible && window->WasActive) {
            front_panels_.at(number(workspace_)) = panel;
        }
    }
    if (workspace_ == Workspace::Modeling) {
        viewport_.stop_modeling(doc());
    }
    workspace_ = workspace;
    std::filesystem::path file = layout_file_;
    if (!file.empty()) {
        file.replace_filename(layout_file_.stem().concat(workspaces.at(number(workspace)).file));
        file += layout_file_.extension();
    }
    // Without a layout of its own yet, it begins with the usual one.
    reset_layout_ = !imgui_.use_layout(file, layouts_.at(number(workspace)));
    if (const char* front = front_panels_.at(number(workspace));
        front != nullptr && wanted_frames_ == 0) {
        bring_to_front(front);
    }
    if (workspace == Workspace::Rigging && !player_) {
        viewport_.frame_rig(doc());
    }
    if (workspace == Workspace::Modeling && !viewport_.modeling() && !player_) {
        const scene::Entity entity = doc().scene().find(doc().selection());
        if (entity != scene::Entity{} && doc().scene().shape(entity)) {
            viewport_.toggle_modeling(doc());
        }
    }
}

void Studio::Impl::draw_workspace_tabs() {
    float width = 0.0F;
    const float gap = ui::px(18.0F);
    for (const WorkspaceLook& look : workspaces) {
        width += ImGui::CalcTextSize(look.name).x + ui::px(24.0F) + gap;
    }
    // The buttons at the right need their place, too.
    const float space = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - ui::px(260.0F);
    const bool words = width < space;
    const float height = ImGui::GetWindowHeight();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui::px(14.0F));
    for (const WorkspaceLook& look : workspaces) {
        const bool active = workspace_ == look.workspace;
        const std::string text =
            words ? std::format("{}  {}", look.icon, look.name) : std::string(look.icon);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        ImGui::SetCursorPosY(0.0F);
        const ImVec2 low = ImGui::GetCursorScreenPos();
        const float wide = size.x + gap;
        if (ImGui::InvisibleButton(look.name, {wide, height})) {
            next_workspace_ = look.workspace;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::SetItemTooltip("%s", look.help);
        ImDrawList& list = *ImGui::GetWindowDrawList();
        if (active) {
            list.AddRectFilled({low.x, low.y + height - ui::px(2.0F)},
                               {low.x + wide, low.y + height}, ui::packed(ui::colour::accent));
        }
        if (active || hovered) {
            list.AddRectFilled(low, {low.x + wide, low.y + height},
                               ui::packed(ui::faded(ui::colour::accent, active ? 0.30F : 0.10F)));
        }
        list.AddText({low.x + gap * 0.5F, low.y + (height - size.y) * 0.5F},
                     ui::packed(active || hovered ? ui::colour::text : ui::colour::quiet),
                     text.c_str());
        ImGui::SameLine(0.0F, 0.0F);
    }
}

Result<ray::FrameInput> Studio::Impl::frame(ray::Extent extent, float seconds) {
    measure(seconds);
    const auto start = Clock::now();
    measured_ = {};
    if (const auto next = std::exchange(next_workspace_, std::nullopt)) {
        enter(*next);
    }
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
            const auto play_start = Clock::now();
            player_->advance(seconds);
            measured_[Stage::Play] = milliseconds_since(play_start);
        }
        timeline_.advance(doc(), seconds);
        smooth_seconds_ += (seconds - smooth_seconds_) * 0.1F;
        const std::uint64_t revision = doc().revision();
        follow_document();
        // While playing, changes would seem to be lost or would come at the wrong time.
        using enum Workspace;
        update_assets(seconds);
        if (workspace_ != Game && workspace_ != Materials) {
            ImGui::BeginDisabled(playing());
            hierarchy_.draw(doc());
            inspector_.stack_elsewhere = workspace_ == Effects;
            inspector_.draw(doc(),
                            {scene_renderer_->models(), scene_renderer_->materials(),
                             scene_renderer_->pictures(), assets_ ? &*assets_ : nullptr},
                            viewport_);
            ImGui::EndDisabled();
            handle_wishes();
        }
        // In the order of their tabs.
        if (working_on({Scene, Materials, Effects})) {
            draw_files();
        } else {
            files_.hide();
        }
        if (working_on({Materials})) {
            draw_materials();
        }
        report_visibly(materials_.update(scene_renderer_->materials(), seconds));
        update_effect(seconds);
        if (working_on({Effects})) {
            draw_effects();
        }
        if (working_on({Rigging})) {
            ImGui::BeginDisabled(playing());
            rig_.draw(doc(), viewport_);
            ImGui::EndDisabled();
        }
        if (working_on({Scene, Rigging, Animation, Effects})) {
            timeline_.draw(doc(), player_ ? std::optional(player_->time()) : std::nullopt);
        } else {
            timeline_.hide();
        }
        if (working_on({Scene})) {
            console_.draw();
            draw_performance();
        } else {
            performance_.hide();
        }
        if (wanted_frames_ > 0) {
            --wanted_frames_;
            ImGui::SetWindowFocus(wanted_panel_);
        }
        if (workspace_ != Materials) {
            viewport_.clean = workspace_ == Game;
            viewport_.rigging = workspace_ == Rigging;
            viewport_.show_bones = working_on({Rigging, Animation});
            viewport_.statistics = show_statistics_ ? statistics() : std::vector<std::string>{};
            viewport = viewport_.draw(doc(), playing());
        }
        watch_speed(seconds);
        if (viewport_.quality != known_quality_) { // Chosen here or in the menu.
            known_quality_ = viewport_.quality;
            if (!test_.running()) {
                settings_.quality = known_quality_;
                save_settings();
            }
        }
        if (const auto drop = viewport_.take_drop()) {
            const auto effect = EffectSource::from_key(drop->effect);
            report_visibly(!drop->material.empty() ? use_material(drop->on, drop->material)
                           : effect                ? add_effect(*effect, drop->place)
                                                   : add_model(drop->file, drop->place));
        }
        draw_file_browser();
        draw_status_bar();
        if (doc().revision() != revision && ImGui::IsAnyItemActive()) {
            timeline_.stop_preview(); // Or keys would end up all over the timeline.
        }
    }
    draw_unsaved_dialog();
    draw_recovery_dialog();
    if (!ImGui::IsAnyItemActive() && !viewport_.tool_running()) {
        doc().end_gesture();
    }
    update_recovery(seconds);
    const auto ui = imgui_.end_frame();
    if (!ui) {
        return ui.error();
    }
    NF_RETURN_IF_ERROR(viewport);

    measured_[Stage::Interface] = milliseconds_since(start) - measured_[Stage::Play];

    const auto scene_start = Clock::now();
    ray::FrameInput input;
    input.extent = extent;
    const Vec3 gap = linear_from_srgb({ui::colour::gap.x, ui::colour::gap.y, ui::colour::gap.z});
    input.clear_colour = {gap.x, gap.y, gap.z, 1.0F};
    input.ui = ui.value();
    if (showing_start_) {
        return input;
    }
    // The clouds only move along with everything else, so that nothing has to be drawn anew
    // while the scene rests.
    const float seconds_shown = player_ ? static_cast<float>(player_->time()) : doc().time();
    // Effects have a clock of their own, since a fire that stands still says little.
    const bool own_time = !player_ && !timeline_.previewing() && viewport_.live_effects;
    const double effects_shown = own_time ? effect_time_ : static_cast<double>(seconds_shown);
    views_.clear();
    if (workspace_ == Workspace::Materials) { // The scene is not visible there.
        if (const auto view = materials_.view(*scene_renderer_, effect_time_)) {
            views_.push_back(*view);
        }
        effects_running_ = materials_.moves();
        if (effects_running_) {
            effect_time_ += static_cast<double>(std::min(seconds, 0.25F));
        }
        previews_->collect(seconds, views_);
        input.offscreen_views = views_;
        measured_[Stage::Scene] = milliseconds_since(scene_start);
        return input;
    }
    scene_renderer_->at_rest = player_ ? scene::EntityId{} : viewport_.modeled();
    scene_renderer_->weight_view.reset();
    if (RigEditor& rig = viewport_.rig(); workspace_ == Workspace::Rigging && !player_ &&
                                          rig.object().valid() &&
                                          rig.mode() == RigEditor::Mode::Paint) {
        // A bone without weights is blue everywhere.
        constexpr std::uint32_t none = 0xFFFF;
        scene_renderer_->weight_view = SceneRenderer::WeightView{
            rig.object(), rig.weight_number(doc().scene()).value_or(none)};
    }
    scene_renderer_->ripples = player_ ? player_->ripples() : std::vector<scene::Ripples>{};
    const SceneRenderer::Picture picture =
        scene_renderer_->collect(shown_scene(), seconds_shown, effects_shown);
    effects_running_ = own_time && picture.moves;
    if (effects_running_) {
        effect_time_ += static_cast<double>(std::min(seconds, 0.25F));
    }
    if (const auto view = viewport_.view(picture)) {
        views_.push_back(*view); // Always the first one.
    }
    previews_->collect(seconds, views_);
    input.offscreen_views = views_;
    measured_[Stage::Scene] = milliseconds_since(scene_start);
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
    close_effect();
    report(materials_.close(scene_renderer_->materials())); // Saves what is not saved yet.
    materials_.forget();
    log::info("studio", "Project {} in {}", project.name(), display_path(project.folder()));
    project_ = std::move(project);
    assets_.emplace(project_->folder());
    const auto finder = [this](AssetId id) { return assets_->find(id); };
    for (SceneRenderer* scenes : {scene_renderer_.get(), &previews_->scenes()}) {
        scenes->models().set_finder(finder);
        scenes->materials().set_finder(finder);
        scenes->pictures().set_finder(finder);
        scenes->effects().set_finder(finder);
    }
    settings_.add_recent(project_->folder());
    save_settings();
    files_.refresh();
}

void Studio::Impl::close_project() {
    close_effect();
    report(materials_.close(scene_renderer_->materials()));
    materials_.forget();
    for (SceneRenderer* scenes : {scene_renderer_.get(), &previews_->scenes()}) {
        scenes->models().set_finder(nullptr);
        scenes->materials().set_finder(nullptr);
        scenes->pictures().set_finder(nullptr);
        scenes->effects().set_finder(nullptr);
    }
    assets_.reset();
    project_.reset();
}

void Studio::Impl::update_assets(float seconds) {
    seconds_since_scan_ += seconds;
    if (assets_ && seconds_since_scan_ >= 2.0F && !ImGui::IsAnyItemActive()) {
        seconds_since_scan_ = 0.0F;
        assets_->scan();
        report(materials_.follow_file(*assets_));
        for (SceneRenderer* scenes : {scene_renderer_.get(), &previews_->scenes()}) {
            scenes->models().refresh();
            scenes->materials().refresh();
            scenes->pictures().refresh();
            scenes->effects().refresh();
        }
    }
}

void Studio::Impl::toggle_play() {
    if (player_) {
        stop();
        return;
    }
    viewport_.stop_modeling(document_);
    auto player = ScenePlayer::create(document_.scene(), [this](AssetId id) {
        const ModelCache::Model* model = scene_renderer_->models().get(id);
        return model != nullptr ? &model->data : nullptr;
    });
    if (!player) {
        report_visibly(player.error());
        return;
    }
    timeline_.stop_preview();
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
    const float size = 26.0F;
    // Beside the quick buttons, with space for the time.
    const float right = ui::px(player_ ? 72.0F : 24.0F) + ui::group_width(3, size) * 2.0F;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - right));
    const float y = (ImGui::GetWindowHeight() - ui::px(size)) * 0.5F;
    const auto next = [y] {
        ImGui::SameLine(0.0F, ui::px(2.0F));
        ImGui::SetCursorPosY(y);
    };
    ImGui::SetCursorPosY(y);
    bool toggled = ui::icon_button({.icon = player_ ? icon::stop : icon::play,
                                    .id = "play",
                                    .help = player_ ? "Stop, and go back to how it was. Key: F5"
                                                    : "Play with physics. Key: F5",
                                    .active = true,
                                    .active_colour = player_ ? ui::colour::error : ui::colour::play,
                                    .size = size});
    next();
    if (ui::icon_button({.icon = icon::pause,
                         .id = "pause",
                         .help = paused_ ? "Go on. Key: F6" : "Pause. Key: F6",
                         .active = paused_,
                         .enabled = playing(),
                         .size = size})) {
        paused_ = !paused_;
    }
    next();
    if (ui::icon_button({.icon = icon::step,
                         .id = "step",
                         .help = "One step, while paused. Key: F7",
                         .enabled = playing() && paused_,
                         .size = size})) {
        player_->step();
    }
    if (player_) {
        ImGui::SameLine(0.0F, ui::px(8.0F));
        const ImVec2 at{ImGui::GetCursorScreenPos().x,
                        ImGui::GetWindowPos().y +
                            (ImGui::GetWindowHeight() - ImGui::GetTextLineHeight()) * 0.5F};
        ImGui::GetWindowDrawList()->AddText(at, ui::packed(ui::colour::quiet),
                                            std::format("{:.1f} s", player_->time()).c_str());
        ImGui::NewLine();
    }
    if (toggled) {
        toggle_play();
    }
}

void Studio::Impl::draw_quick_buttons() {
    const float size = 26.0F;
    ImGui::SameLine(ImGui::GetWindowWidth() - ui::group_width(3, size) - ui::px(12.0F));
    const float y = (ImGui::GetWindowHeight() - ui::px(size)) * 0.5F;
    const auto next = [y] {
        ImGui::SameLine(0.0F, ui::px(2.0F));
        ImGui::SetCursorPosY(y);
    };
    ImGui::SetCursorPosY(y);
    // In its tab, they belong to the material.
    MaterialEditor* material = workspace_ == Workspace::Materials ? materials_.editor() : nullptr;
    const bool here = workspace_ != Workspace::Materials;
    const std::string undo =
        here ? "Undo " + doc().undo_label() + ". Keys: Ctrl+Z" : "Undo. Keys: Ctrl+Z";
    const std::string redo =
        here ? "Redo " + doc().redo_label() + ". Keys: Ctrl+Y" : "Redo. Keys: Ctrl+Y";
    if (ui::icon_button({.icon = icon::undo,
                         .id = "undo",
                         .help = undo.c_str(),
                         .enabled = here ? !player_ && doc().can_undo()
                                         : material != nullptr && material->can_undo(),
                         .size = size})) {
        here ? doc().undo() : material->undo();
    }
    next();
    if (ui::icon_button({.icon = icon::redo,
                         .id = "redo",
                         .help = redo.c_str(),
                         .enabled = here ? !player_ && doc().can_redo()
                                         : material != nullptr && material->can_redo(),
                         .size = size})) {
        here ? doc().redo() : material->redo();
    }
    next();
    if (ui::icon_button({.icon = icon::save,
                         .id = "save",
                         .help = "Save. Keys: Ctrl+S",
                         .active = document_.has_unsaved_changes(),
                         .size = size})) {
        save();
    }
}

void Studio::Impl::draw_status_bar() {
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::colour::bar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::px(12.0F), ui::px(4.0F)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {0.0F, 0.0F});
    const bool shown = ImGui::BeginViewportSideBar(
        "##status", ImGui::GetMainViewport(), ImGuiDir_Down,
        ImGui::GetTextLineHeight() + ui::px(9.0F),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    if (shown) {
        std::string facts = std::format("{} objects", doc().scene().size());
        if (const std::size_t count = doc().selected().size(); count > 0) {
            facts = std::format("{} selected    ", count) + facts;
        }
        if (animating()) {
            facts += std::format("    {:.0f} fps", 1.0F / std::max(smooth_seconds_, 0.001F));
        }
        const float width = ImGui::CalcTextSize(facts.c_str()).x;
        const float space = ImGui::GetContentRegionAvail().x;
        if (const LogRecord* record = console_.latest()) {
            const bool bad = record->level >= LogLevel::Error;
            const bool odd = record->level == LogLevel::Warning;
            const ImVec4 tint = bad   ? ui::colour::error
                                : odd ? ui::colour::warning
                                      : ui::colour::quiet;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImDrawList& list = *ImGui::GetWindowDrawList();
            list.AddText(at, ui::packed(tint),
                         bad   ? icon::error
                         : odd ? icon::warning
                               : icon::info);
            ui::fitted_text(list, {at.x + ui::px(22.0F), at.y}, space - width - ui::px(60.0F),
                            ui::packed(tint), record->message.c_str());
            if (ImGui::InvisibleButton("message", {std::max(space - width - ui::px(40.0F), 1.0F),
                                                   ImGui::GetTextLineHeight()})) {
                ImGui::SetWindowFocus("Console");
            }
            ImGui::SetItemTooltip("Open the console");
            ImGui::SameLine();
        }
        ImGui::SameLine(ImGui::GetWindowWidth() - width - ui::px(12.0F));
        ImGui::TextDisabled("%s", facts.c_str());
    }
    ImGui::End();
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
    const auto created =
        doc().create(display_path(file.stem()), components, {}, {place, {}, {1.0F, 1.0F, 1.0F}});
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
    const auto copy = assets_->import(file, import_folder());
    if (!copy) {
        return copy.error();
    }
    log::info("studio", "Imported {}", display_path(copy.value().filename()));
    files_.show(copy.value().parent_path());
    return add_model(copy.value(), viewport_.middle(doc().scene()));
}

Status Studio::Impl::use_picture(scene::EntityId id, const std::filesystem::path& file) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Pictures need a project. See File > Projects.");
    }
    const scene::Entity entity = doc().scene().find(id);
    if (entity == scene::Entity{} || !doc().scene().components(entity).particles) {
        return make_error(ErrorCode::NotFound, "The particles for this picture are gone.");
    }
    const auto asset = assets_->id_of(file);
    if (!asset) {
        return asset.error();
    }
    PictureCache& pictures = scene_renderer_->pictures();
    pictures.refresh();
    if (pictures.get(asset.value()) == nullptr) {
        return make_error(ErrorCode::InvalidArgument, "{}", pictures.problem(asset.value()));
    }
    scene::Components components = doc().scene().components(entity);
    using scene::ModuleType;
    scene::ParticleModule* sprite = components.particles->find(ModuleType::Sprite);
    if (sprite == nullptr) {
        sprite = &components.particles->add(scene::make_module(ModuleType::Sprite));
    }
    sprite->choice = scene::picture_look;
    sprite->picture = asset.value();
    return doc().set_components(id, components);
}

Status Studio::Impl::import_picture(const std::filesystem::path& file) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Pictures need a project. See File > Projects.");
    }
    const auto copy = assets_->import(file, import_folder());
    if (!copy) {
        return copy.error();
    }
    Status used;
    if (workspace_ == Workspace::Materials) {
        const auto bytes = read_file(copy.value(), 256ULL * 1024 * 1024);
        const auto image =
            bytes ? decode_image({reinterpret_cast<const std::uint8_t*>(bytes.value().data()),
                                  bytes.value().size()})
                  : Result<Image>(bytes.error());
        const auto id = image ? assets_->id_of(copy.value()) : Result<AssetId>(image.error());
        if (id) {
            const std::string name = display_path(copy.value().filename());
            if (picture_for_node_) {
                materials_.give_picture(id.value(), name);
            } else {
                materials_.add_picture(id.value(), name);
            }
        } else {
            used = id.error();
        }
    } else {
        used = use_picture(picture_for_, copy.value());
    }
    if (!used) { // Nothing useless stays in the project.
        std::error_code ignored;
        std::filesystem::remove(copy.value(), ignored);
        std::filesystem::path record = copy.value();
        record += project::asset_file_extension;
        std::filesystem::remove(record, ignored);
        return used;
    }
    assets_->scan(); // So that it is in the list right away.
    files_.refresh();
    log::info("studio", "Imported {}", display_path(copy.value().filename()));
    return {};
}

Status Studio::Impl::add_effect(const EffectSource& source, Vec3 place) {
    if (player_) {
        return make_error(ErrorCode::InvalidArgument, "Stop playing before you add an effect.");
    }
    const auto effect = source.load();
    if (!effect) {
        return effect.error();
    }
    place.y = std::max(place.y, 0.0F);
    effect_time_ = 0.0; // So that one sees it from the beginning.
    if (source.ready_made || !assets_) {
        doc().insert(effect.value(), place);
        return {};
    }
    // The scene only refers to a file, so that it follows when that changes.
    const auto id = assets_->id_of(source.file);
    if (!id) {
        return id.error();
    }
    if (editing_effect() && id.value() == effect_->id) {
        return make_error(ErrorCode::InvalidArgument, "An effect cannot be a part of itself");
    }
    scene::Components components;
    components.effect = scene::EffectComponent{id.value()};
    const auto created = doc().create(source.name(), components, {}, {place, {}, {1, 1, 1}});
    return created ? Status() : created.error();
}

Status Studio::Impl::save_effect(const std::string& name) {
    const scene::Entity effect =
        scene::effect_around(doc().scene(), doc().scene().find(doc().selection()));
    if (effect == scene::Entity{} || !project_) {
        return make_error(ErrorCode::NotFound, "Select an effect of an open project first.");
    }
    auto alone = doc().extract(doc().scene().id(effect));
    if (!alone) {
        return alone.error();
    }
    // Whoever uses it finds it in the scene under the name of the template.
    alone.value().set_name(alone.value().children({}).front(), name);
    std::error_code error;
    std::filesystem::create_directories(effects_folder(), error);
    const auto file =
        effects_folder() / path_from_utf8(name + std::string(scene::effect_file_extension));
    NF_RETURN_IF_ERROR(scene::save_scene(alone.value(), file));
    log::info("studio", "Saved the template {}", name);
    effects_.rescan();
    files_.refresh();
    return {};
}

Result<std::filesystem::path> Studio::Impl::new_effect_file(const std::filesystem::path& folder,
                                                            const EffectSource& from) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const bool plain = !from.ready_made && from.file.empty();
    scene::Scene made;
    if (plain) {
        scene::add_empty_effect(made);
    } else if (auto loaded = from.load()) {
        made = std::move(loaded).value();
    } else {
        return loaded.error();
    }
    const std::filesystem::path file = project::free_path(
        folder, plain ? std::string("New effect") : from.name(), scene::effect_file_extension);
    made.set_name(made.children({}).front(), display_path(file.stem()));
    NF_RETURN_IF_ERROR(scene::save_scene(made, file));
    files_changed();
    return file;
}

Status Studio::Impl::open_effect(const std::filesystem::path& file) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Effects need a project. See File > Projects.");
    }
    const auto id = assets_->id_of(file);
    if (!id) {
        return id.error();
    }
    auto opened = Document::open(file);
    if (!opened) {
        return opened.error();
    }
    const scene::Scene& scene = opened.value().scene();
    NF_RETURN_IF_ERROR(scene::check_effect(scene));
    if (player_) {
        return make_error(ErrorCode::InvalidArgument, "Stop playing before you open an effect.");
    }
    close_effect();
    Document document = std::move(opened).value();
    const scene::EntityId root = document.scene().id(document.scene().children({}).front());
    document.keep_together(root);
    const auto emitters = scene::emitters_in(document.scene(), document.scene().find(root));
    document.select(emitters.empty() ? root : document.scene().id(emitters.front()));
    const std::uint64_t revision = document.revision();
    effect_.emplace(
        EffectFile{std::move(document), file, id.value(), version_of(file), revision, 0.0F});
    effect_time_ = 0.0;
    const EffectBounds bounds =
        bounds_of(effect_->document.scene(), best_moment(effect_->document.scene()));
    effect_camera_ =
        scene::OrbitCamera(bounds.centre, bounds.radius * 3.6F, radians(25.0F), radians(8.0F));
    if (workspace_ != Workspace::Effects) {
        next_workspace_ = Workspace::Effects;
    }
    follow_document();
    return {};
}

Status Studio::Impl::save_effect_file() {
    if (!effect_ || !effect_->document.has_unsaved_changes()) {
        return {};
    }
    NF_RETURN_IF_ERROR(effect_->document.save(effect_->path));
    effect_->version = version_of(effect_->path);
    for (SceneRenderer* scenes : {scene_renderer_.get(), &previews_->scenes()}) {
        scenes->effects().refresh();
    }
    files_.refresh();
    effects_.rescan();
    return {};
}

void Studio::Impl::close_effect() {
    if (!effect_) {
        return;
    }
    report(save_effect_file());
    viewport_.stop_modeling(effect_->document);
    effect_.reset();
    follow_document();
}

void Studio::Impl::update_effect(float seconds) {
    if (!effect_) {
        return;
    }
    const std::uint64_t revision = effect_->document.revision();
    effect_->rest = revision == effect_->seen ? effect_->rest + seconds : 0.0F;
    effect_->seen = revision;
    constexpr float calm = 0.5F;
    if (effect_->document.has_unsaved_changes() && effect_->rest >= calm &&
        !ImGui::IsAnyItemActive()) {
        effect_->rest = 0.0F; // If it cannot be saved, the next try is not right away.
        report_visibly(save_effect_file());
    }
}

void Studio::Impl::follow_document() {
    if (editing_effect() == effect_shown_) {
        return;
    }
    effect_shown_ = editing_effect();
    timeline_.stop_preview();
    (effect_shown_ ? scene_camera_ : effect_camera_) = viewport_.camera();
    viewport_.set_camera(effect_shown_ ? effect_camera_ : scene_camera_);
}

Status Studio::Impl::unpack_effect(scene::EntityId id, const std::filesystem::path& file) {
    const auto loaded = EffectSource{std::nullopt, file}.load();
    if (!loaded) {
        return loaded.error();
    }
    const scene::Scene& from = loaded.value();
    const scene::Entity entity = doc().scene().find(id);
    if (entity == scene::Entity{}) {
        return make_error(ErrorCode::NotFound, "The effect is gone.");
    }
    const scene::Entity root = from.children({}).front();
    SceneEdit edit;
    scene::Components components = doc().scene().components(entity);
    components.effect.reset();
    components.particles = from.components(root).particles;
    edit.change.push_back({id, doc().scene().local(entity), components});
    const auto add_below = [&](const auto& self, scene::Entity parent,
                               scene::EntityId below) -> void {
        for (const scene::Entity child : from.children(parent)) {
            const scene::EntityId made = scene::EntityId::generate();
            edit.create.push_back(
                {made, below, from.name(child), from.local(child), from.components(child)});
            self(self, child, made);
        }
    };
    add_below(add_below, root, id);
    return doc().apply(edit, "Unpack " + doc().scene().name(entity));
}

void Studio::Impl::draw_effects() {
    std::optional<std::string> selected;
    const scene::Entity effect =
        scene::effect_around(document_.scene(), document_.scene().find(document_.selection()));
    if (effect != scene::Entity{} && !editing_effect()) {
        selected = document_.scene().name(effect);
    }
    const auto wanted = effects_.draw(
        *previews_, project_ ? project_->folder() : std::filesystem::path{}, selected);
    ImGui::BeginDisabled(playing());
    const auto wish =
        emitters_.draw(doc(), *previews_, modules_,
                       editing_effect() ? display_path(effect_->path.stem()) : std::string{});
    ImGui::EndDisabled();
    if (wish.restart) {
        effect_time_ = 0.0;
    }
    if (wish.close) {
        close_effect();
    }
    if (!wanted) {
        return;
    }
    using Kind = EffectsPanel::Request::Kind;
    switch (wanted->kind) {
    case Kind::Restart:
        effect_time_ = 0.0;
        break;
    case Kind::New:
        if (player_) {
            break;
        }
        if (project_) {
            const auto file = new_effect_file(effects_folder(), wanted->source);
            report_visibly(file ? open_effect(file.value()) : Status(file.error()));
        } else { // Then it can only be in the scene.
            scene::Scene made;
            scene::add_empty_effect(made);
            Vec3 place = viewport_.middle(doc().scene());
            place.y = std::max(place.y, 0.0F);
            doc().insert(made, place);
            effect_time_ = 0.0;
        }
        break;
    case Kind::Add:
        report_visibly(add_effect(wanted->source, viewport_.middle(doc().scene())));
        break;
    case Kind::Open:
        report_visibly(open_effect(wanted->source.file));
        break;
    case Kind::Save:
        report_visibly(save_effect(wanted->name));
        break;
    case Kind::Delete:
        report_visibly(delete_files({wanted->source.file}));
        break;
    }
}

void Studio::Impl::files_changed() {
    if (!assets_) {
        return;
    }
    assets_->scan();
    files_.refresh();
    effects_.rescan();
    for (SceneRenderer* scenes : {scene_renderer_.get(), &previews_->scenes()}) {
        scenes->models().refresh();
        scenes->materials().refresh();
        scenes->pictures().refresh();
        scenes->effects().refresh();
    }
    report(materials_.follow_file(*assets_));
    if (effect_) {
        if (const auto file = assets_->find(effect_->id)) {
            effect_->path = *file;
        } else { // It was deleted, and must not come back by being saved.
            viewport_.stop_modeling(effect_->document);
            effect_.reset();
            follow_document();
        }
    }
}

Status Studio::Impl::move_file(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (!project_) {
        return {};
    }
    // What is open is saved first, or it would be saved to the old place.
    NF_RETURN_IF_ERROR(materials_.save(scene_renderer_->materials()));
    NF_RETURN_IF_ERROR(save_effect_file());
    NF_RETURN_IF_ERROR(project::move_file(from, to));
    const auto moved = [&](const std::filesystem::path& path) {
        const auto inner = path.lexically_relative(from);
        return inner == "." ? to : (to / inner).lexically_normal();
    };
    if (!document_.path().empty() && project::is_within(document_.path(), from)) {
        document_.follow(moved(document_.path()));
    }
    Status status;
    if (const auto start = project_->resolve(project_->start_scene());
        start && project::is_within(start.value(), from)) {
        project::Project changed = *project_;
        const auto inner = changed.inner_path(moved(start.value()));
        status = inner ? changed.set_start_scene(*inner)
                       : Status(make_error(ErrorCode::InvalidArgument,
                                           "The start scene is not in the project any more"));
        if (status) {
            status = changed.save();
        }
        if (status) {
            project_ = std::move(changed);
        }
    }
    files_changed();
    return status;
}

Status Studio::Impl::move_files(const std::vector<std::filesystem::path>& files,
                                const std::filesystem::path& folder) {
    for (const std::filesystem::path& file : files) {
        if (file != folder) { // One of several selected ones may be where they are dropped.
            NF_RETURN_IF_ERROR(move_file(file, folder / file.filename()));
        }
    }
    return {};
}

Status Studio::Impl::delete_files(const std::vector<std::filesystem::path>& files) {
    if (!project_) {
        return {};
    }
    const auto start = project_->resolve(project_->start_scene());
    for (const std::filesystem::path& file : files) {
        if (!document_.path().empty() && project::is_within(document_.path(), file)) {
            return make_error(ErrorCode::InvalidArgument,
                              "The scene that is open cannot be deleted. Open another one first.");
        }
        if (start && project::is_within(start.value(), file)) {
            return make_error(ErrorCode::InvalidArgument,
                              "The start scene cannot be deleted. Choose another one first.");
        }
        if (project::is_within(project_->folder() / project::project_file_name, file)) {
            return make_error(ErrorCode::InvalidArgument,
                              "The project itself cannot be deleted here.");
        }
    }
    NF_RETURN_IF_ERROR(materials_.save(scene_renderer_->materials()));
    Status status = save_effect_file();
    for (const std::filesystem::path& file : files) {
        if (const auto place = project::trash_file(project_->folder(), file); !place) {
            status = place.error();
        } else {
            log::info("studio", "Deleted {}. It is in the folder {} of the project",
                      display_path(file.filename()), project::trash_folder);
        }
    }
    files_changed();
    return status;
}

Status Studio::Impl::do_with_files(const FilesPanel::Request& wanted) {
    using Kind = FilesPanel::Request::Kind;
    const std::filesystem::path folder = files_.folder();
    const Vec3 middle = viewport_.middle(doc().scene());
    const auto name_it = [this](const Result<std::filesystem::path>& made) {
        if (made) {
            files_changed();
            files_.begin_naming(made.value());
        }
        return made ? Status() : Status(made.error());
    };
    std::error_code error;
    switch (wanted.kind) {
    case Kind::Import:
        picture_for_node_ = false;
        show_import_dialog(workspace_ == Workspace::Materials ? FileBrowser::Mode::Picture
                                                              : FileBrowser::Mode::Model);
        return {};
    case Kind::AddModel:
        return add_model(wanted.files[0], middle);
    case Kind::AddEffect:
        return add_effect({std::nullopt, wanted.files[0]}, middle);
    case Kind::OpenEffect:
        return open_effect(wanted.files[0]);
    case Kind::OpenMaterial:
        return open_material(wanted.files[0]);
    case Kind::OpenScene:
        request([this, file = wanted.files[0]] { report(open_scene(file)); });
        return {};
    case Kind::SetStartScene: {
        const auto inner = project_->inner_path(wanted.files[0]);
        if (!inner) {
            return {};
        }
        project::Project changed = *project_;
        NF_RETURN_IF_ERROR(changed.set_start_scene(*inner));
        NF_RETURN_IF_ERROR(changed.save());
        project_ = std::move(changed);
        return {};
    }
    case Kind::NewFolder: {
        const std::filesystem::path path = project::free_path(folder, "New folder", "");
        if (!std::filesystem::create_directory(path, error)) {
            return make_error(ErrorCode::Io, "Cannot create '{}'", display_path(path));
        }
        return name_it(path);
    }
    case Kind::NewScene: {
        const std::filesystem::path path = project::free_path(folder, "New scene", ".nfscene");
        NF_RETURN_IF_ERROR(Document().save(path));
        return name_it(path);
    }
    case Kind::NewMaterial:
        return name_it(new_material_file(folder, wanted.number));
    case Kind::NewEffect:
        return name_it(new_effect_file(folder, {wanted.effect, {}}));
    case Kind::Rename:
        NF_RETURN_IF_ERROR(move_file(wanted.files[0], wanted.target));
        files_.select({wanted.target});
        return {};
    case Kind::Move:
        return move_files(wanted.files, wanted.target);
    case Kind::Duplicate: {
        NF_RETURN_IF_ERROR(materials_.save(scene_renderer_->materials()));
        NF_RETURN_IF_ERROR(save_effect_file());
        std::vector<std::filesystem::path> copies;
        for (const std::filesystem::path& file : wanted.files) {
            auto copy = project::duplicate_file(file);
            if (!copy) {
                return copy.error();
            }
            copies.push_back(std::move(copy).value());
        }
        files_changed();
        files_.select(copies);
        return {};
    }
    case Kind::Delete:
        return delete_files(wanted.files);
    }
    return {};
}

void Studio::Impl::handle_wishes() {
    const auto picture = inspector_.take_picture_wish();
    const auto material = inspector_.take_material_wish();
    const auto effect = inspector_.take_effect_wish();
    if (player_) {
        return;
    }
    if (effect) {
        report_visibly(effect->unpack ? unpack_effect(effect->entity, effect->file)
                                      : open_effect(effect->file));
    }
    if (picture && picture->file.empty()) {
        picture_for_ = picture->entity;
        show_import_dialog(FileBrowser::Mode::Picture);
    } else if (picture) {
        report_visibly(use_picture(picture->entity, picture->file));
    }
    if (!material) {
        return;
    }
    using Kind = InspectorPanel::MaterialWish::Kind;
    switch (material->kind) {
    case Kind::Use:
        report_visibly(use_material(material->entity, material->file));
        break;
    case Kind::None:
        report_visibly(use_material(material->entity, std::nullopt));
        break;
    case Kind::New:
        report_visibly(new_material(0, material->entity));
        break;
    case Kind::Edit: {
        const scene::Entity entity = doc().scene().find(material->entity);
        if (entity == scene::Entity{} || !assets_) {
            break;
        }
        const scene::Components& components = doc().scene().components(entity);
        const auto id = components.shape   ? components.shape->material
                        : components.model ? components.model->material
                                           : std::nullopt;
        if (const auto file = id ? assets_->find(*id) : std::nullopt) {
            report_visibly(open_material(*file));
        }
        break;
    }
    }
}

Status Studio::Impl::open_material(const std::filesystem::path& file) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Materials need a project. See File > Projects.");
    }
    const auto id = assets_->id_of(file);
    if (!id) {
        return id.error();
    }
    NF_RETURN_IF_ERROR(materials_.close(scene_renderer_->materials()));
    NF_RETURN_IF_ERROR(materials_.open(id.value(), file));
    next_workspace_ = Workspace::Materials;
    return {};
}

Result<std::filesystem::path> Studio::Impl::new_material_file(const std::filesystem::path& folder,
                                                              std::size_t number) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Materials need a project. See File > Projects.");
    }
    const material::Template& from = material::templates()[number];
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const std::filesystem::path file =
        project::free_path(folder, number == 0 ? std::string_view("New material") : from.name,
                           material::material_file_extension);
    MaterialEditor nodes{from.make()};
    nodes.arrange();
    NF_RETURN_IF_ERROR(material::save_material(nodes.graph(), file));
    files_changed(); // So that it is in the lists right away.
    return file;
}

Status Studio::Impl::new_material(std::size_t number, scene::EntityId entity) {
    const auto file = new_material_file(
        project_ ? project_->folder() / "materials" : std::filesystem::path{}, number);
    if (!file) {
        return file.error();
    }
    if (entity.valid()) {
        NF_RETURN_IF_ERROR(use_material(entity, file.value()));
    }
    return open_material(file.value());
}

Status Studio::Impl::use_material(scene::EntityId id, const std::filesystem::path& file) {
    if (!assets_) {
        return make_error(ErrorCode::NotFound, "Materials need a project. See File > Projects.");
    }
    const auto material = assets_->id_of(file);
    return material ? use_material(id, std::optional(material.value())) : Status(material.error());
}

Status Studio::Impl::use_material(scene::EntityId id, std::optional<AssetId> material) {
    if (player_) {
        return make_error(ErrorCode::InvalidArgument, "Stop playing before you change a material.");
    }
    const scene::Entity entity = doc().scene().find(id);
    if (entity == scene::Entity{}) {
        return make_error(ErrorCode::NotFound, "Drop the material onto an object.");
    }
    scene::Components components = doc().scene().components(entity);
    if (!components.shape && !components.model) {
        return make_error(ErrorCode::InvalidArgument, "Only shapes and models have a material.");
    }
    if (components.shape) {
        components.shape->material = material;
    }
    if (components.model) {
        components.model->material = material;
    }
    return doc().set_components(id, components);
}

Status Studio::Impl::rename_material(const std::string& name) {
    const auto id = materials_.opened();
    const auto file = id && assets_ ? assets_->find(*id) : std::nullopt;
    if (!file) {
        return {};
    }
    if (const auto problem = project::file_name_problem(name)) {
        return make_error(ErrorCode::InvalidArgument, "{}", *problem);
    }
    std::filesystem::path target = *file;
    target.replace_filename(path_from_utf8(name + std::string(material::material_file_extension)));
    return move_file(*file, target);
}

void Studio::Impl::draw_materials() {
    const scene::Entity selected = doc().scene().find(doc().selection());
    const bool can_use =
        !player_ && selected != scene::Entity{} &&
        (doc().scene().shape(selected) || doc().scene().components(selected).model);
    const auto wanted = materials_.draw(
        {*previews_, scene_renderer_->materials(), assets_ ? &*assets_ : nullptr, can_use});
    if (!wanted) {
        return;
    }
    using Kind = MaterialsPanel::Request::Kind;
    switch (wanted->kind) {
    case Kind::New:
        report_visibly(new_material(wanted->number, {}));
        break;
    case Kind::Open:
        report_visibly(open_material(wanted->file));
        break;
    case Kind::ImportPicture:
        picture_for_node_ = true;
        show_import_dialog(FileBrowser::Mode::Picture);
        break;
    case Kind::Use:
        if (const Status used = use_material(doc().selection(), materials_.opened()); used) {
            log::info("studio", "{} has the material now", doc().scene().name(selected));
        } else {
            report_visibly(used);
        }
        break;
    case Kind::Rename:
        report_visibly(rename_material(wanted->name));
        break;
    case Kind::Delete:
        report_visibly(delete_files({wanted->file}));
        break;
    }
}

void Studio::Impl::show_import_dialog(FileBrowser::Mode mode) {
    std::error_code error;
    if (last_import_folder_.empty()) {
        if (const auto home = platform::home_directory()) {
            const auto downloads = home.value() / "Downloads";
            last_import_folder_ =
                std::filesystem::is_directory(downloads, error) ? downloads : home.value();
        }
    }
    file_browser_.show(mode, last_import_folder_);
}

void Studio::Impl::watch_speed(float seconds) {
    // Frames only follow each other quickly while something moves. Very long ones are not
    // about drawing, for example loading a model.
    constexpr float too_long = 1.0F / 24.0F;
    if (!animating() || test_.running() || seconds > 0.5F) {
        return;
    }
    slow_seconds_ = seconds > too_long ? slow_seconds_ + seconds : 0.0F;
    if (slow_seconds_ < 2.0F || settings_.quality || viewport_.quality == PictureQuality::Fast) {
        return;
    }
    slow_seconds_ = 0.0F;
    viewport_.quality =
        viewport_.quality == PictureQuality::Best ? PictureQuality::Smooth : PictureQuality::Fast;
    known_quality_ = viewport_.quality;
    log::info("studio", "Lowered the quality of the picture, because this computer draws it "
                        "slowly. You can choose it in View > Picture quality");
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
    if (const auto wanted =
            files_.draw(project(), document_.scene(), *previews_, assets_ ? &*assets_ : nullptr)) {
        report_visibly(do_with_files(*wanted));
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
    if (editing_effect()) {
        report_visibly(save_effect_file());
        return;
    }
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
    if (viewport_.modeling() && !player_ && viewport_.tool_running()) {
        viewport_.modeling_keys(doc()); // Everything belongs to the tool.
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
    if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) {
        show_performance();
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
    if (workspace_ == Workspace::Materials) {
        materials_.keys(); // Everything else would change the scene, which one does not see.
        return false;
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        doc().undo();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_Repeat) ||
        pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        doc().redo();
    }
    const bool modeling = viewport_.modeling();
    // In the panel with the files, some keys mean those.
    const bool for_files = files_.focused();
    if (!modeling && !for_files && pressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
        duplicate_selected();
    }
    // Keys without Ctrl must not act while the user types text or numbers.
    const bool typing = ImGui::GetIO().WantTextInput;
    // Claimed, or else it would also jump from button to button.
    if (!typing && pressed(ImGuiKey_Tab, ImGuiInputFlags_RouteOverFocused)) {
        viewport_.toggle_modeling(doc());
        return true;
    }
    if (modeling) {
        if (!typing) {
            viewport_.modeling_keys(doc());
        }
        return !typing;
    }
    if (!typing && !ImGui::IsAnyItemActive()) {
        const bool rigging = workspace_ == Workspace::Rigging;
        if (rigging) {
            viewport_.rig_keys(doc());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !for_files) {
            if (rigging && !timeline_.focused() && viewport_.rig().bone().valid()) {
                viewport_.tell(viewport_.rig().remove_bone(doc())); // And not all below it.
            } else if (timeline_.focused()) {
                timeline_.delete_selected_keys(doc());
            } else {
                delete_selected();
            }
        }
        if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
            report(doc().add_keys(doc().selected(),
                                  {scene::all_channels.begin(), scene::all_channels.end()}));
        }
        // With the keyboard cursor on a button, Space presses that.
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !ImGui::GetIO().NavVisible) {
            timeline_.toggle_preview(doc());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false) && !for_files) {
            hierarchy_.start_renaming(doc());
        }
        for (const auto& [key, tool] :
             {std::pair{ImGuiKey_1, Tool::Select}, std::pair{ImGuiKey_2, Tool::Move},
              std::pair{ImGuiKey_3, Tool::Rotate}, std::pair{ImGuiKey_4, Tool::Scale}}) {
            if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(key, false)) {
                viewport_.set_tool(tool);
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            if (workspace_ == Workspace::Rigging) {
                viewport_.frame_rig(doc());
            }
            viewport_.focus_on(doc(), doc().selection());
        }
    }
    return !typing;
}

void Studio::Impl::draw_menu() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {ui::px(9.0F), ui::px(10.0F)});
    const bool shown = ImGui::BeginMainMenuBar();
    ImGui::PopStyleVar();
    if (!shown) {
        return;
    }
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ui::px(34.0F);
        const float top = (ImGui::GetWindowHeight() - width * ui::logo_height) * 0.5F;
        ui::draw_logo(*ImGui::GetWindowDrawList(), {at.x, ImGui::GetWindowPos().y + top}, width,
                      ui::packed(ui::colour::text));
        ImGui::Dummy({ui::px(38.0F), 1.0F});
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
        const auto history_item = [enabled = !player_ && workspace_ != Workspace::Materials](
                                      const char* verb, const std::string& label,
                                      const char* shortcut) {
            // The part after ### keeps the item's identity when the text changes.
            const std::string text =
                std::string(verb) + (label.empty() ? "" : " " + label) + "###" + verb;
            return ImGui::MenuItem(text.c_str(), shortcut, false, enabled && !label.empty());
        };
        if (history_item("Undo", doc().undo_label(), "Ctrl+Z")) {
            doc().undo();
        }
        if (history_item("Redo", doc().redo_label(), "Ctrl+Y")) {
            doc().redo();
        }
        ImGui::Separator();
        const bool selected =
            !player_ && workspace_ != Workspace::Materials && doc().selection().valid();
        if (ImGui::MenuItem("Rename", "F2", false, selected)) {
            hierarchy_.start_renaming(doc());
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, selected)) {
            duplicate_selected();
        }
        if (ImGui::MenuItem("Delete", "Del", false, selected && !viewport_.modeling())) {
            delete_selected();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Model the shape", "Tab", viewport_.modeling(), selected)) {
            viewport_.toggle_modeling(doc());
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create", !player_)) {
        if (auto chosen = draw_create_items()) {
            editor::create(doc(), std::move(*chosen), {});
        }
        ImGui::Separator();
        if (ImGui::MenuItem((std::string(icon::import) + "   Import model...").c_str(), nullptr,
                            false, assets_.has_value())) {
            show_import_dialog();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Focus on selection", "F", false, doc().selection().valid())) {
            viewport_.focus_on(doc(), doc().selection());
        }
        ImGui::MenuItem("Ground grid", nullptr, &viewport_.show_grid);
        ImGui::MenuItem("Sky, clouds and fog", nullptr, &viewport_.show_sky);
        if (ImGui::BeginMenu("Picture quality")) {
            viewport_.draw_quality_items();
            ImGui::EndMenu();
        }
        ImGui::MenuItem("Move in even steps", nullptr, &viewport_.snap);
        if (ImGui::MenuItem("Preview animation", "Space", timeline_.previewing(), !player_)) {
            timeline_.toggle_preview(doc());
        }
        ImGui::MenuItem("Speed in the viewport", nullptr, &show_statistics_);
        if (ImGui::MenuItem("Performance", "F8")) {
            show_performance();
        }
        if (ImGui::MenuItem("Reset panel layout")) {
            reset_layout_ = true;
        }
        ImGui::EndMenu();
    }
    draw_workspace_tabs();
    draw_play_buttons();
    draw_quick_buttons();
    ImGui::EndMainMenuBar();
}

void Studio::Impl::draw_layout() {
    const ImGuiID root = ImGui::GetID("panels");
    if (reset_layout_ || ImGui::DockBuilderGetNode(root) == nullptr) {
        reset_layout_ = false;
        ImGui::DockBuilderRemoveNode(root);
        ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(root, ImGui::GetMainViewport()->WorkSize);
        // Wide enough for their contents, whatever the size of the text.
        const float total = ImGui::GetMainViewport()->WorkSize.x / ui::px(1.0F);
        const auto part = [](float wanted, float space) {
            return std::clamp(wanted / std::max(space, 1.0F), 0.12F, 0.40F);
        };
        ImGuiID centre = root;
        using enum Workspace;
        if (workspace_ == Materials) {
            ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, part(340.0F, total),
                                                       nullptr, &centre);
            const ImGuiID top =
                ImGui::DockBuilderSplitNode(left, ImGuiDir_Up, 0.44F, nullptr, &left);
            const ImGuiID bottom =
                ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.24F, nullptr, &centre);
            ImGui::DockBuilderDockWindow("Preview", top);
            ImGui::DockBuilderDockWindow("Material details", left);
            ImGui::DockBuilderDockWindow("Project", bottom);
            ImGui::DockBuilderDockWindow("Material graph", centre);
        } else if (workspace_ != Game) {
            // One column for everything about objects, so that the picture gets the space.
            const ImGuiID right = ImGui::DockBuilderSplitNode(
                centre, ImGuiDir_Right, part(310.0F, total), nullptr, &centre);
            ImGuiID lower = right;
            const ImGuiID upper =
                ImGui::DockBuilderSplitNode(lower, ImGuiDir_Up, 0.36F, nullptr, &lower);
            if (workspace_ == Effects) { // What an effect is made of, beside how it looks.
                const ImGuiID system =
                    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.52F, nullptr, &centre);
                ImGui::DockBuilderDockWindow("System", system);
            }
            ImGui::DockBuilderDockWindow("Hierarchy", upper);
            ImGui::DockBuilderDockWindow("Inspector", lower);
        }
        if (workspace_ == Rigging) {
            const ImGuiID left = ImGui::DockBuilderSplitNode(
                centre, ImGuiDir_Left, part(270.0F, total - 310.0F), nullptr, &centre);
            ImGui::DockBuilderDockWindow("Rig", left);
        }
        if (working_on({Scene, Rigging, Animation, Effects})) {
            const float height = workspace_ == Animation ? 0.34F
                                 : workspace_ == Rigging ? 0.22F
                                 : workspace_ == Effects ? 0.31F
                                                         : 0.25F;
            ImGuiID bottom =
                ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, height, nullptr, &centre);
            if (workspace_ == Scene) {
                for (const char* panel : {"Project", "Timeline", "Console", "Performance"}) {
                    ImGui::DockBuilderDockWindow(panel, bottom);
                }
            } else {
                if (workspace_ == Effects) {
                    ImGui::DockBuilderDockWindow("Nex Particles", bottom);
                    ImGui::DockBuilderDockWindow("Project", bottom);
                }
                ImGui::DockBuilderDockWindow("Timeline", bottom);
            }
            if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(bottom)) {
                const char* first = workspace_ == Scene     ? "Project"
                                    : workspace_ == Effects ? "Nex Particles"
                                                            : "Timeline";
                node->SelectedTabId = ImHashStr("#TAB", 0, ImHashStr(first));
            }
        }
        ImGui::DockBuilderDockWindow("Viewport", centre);
        ImGui::DockBuilderFinish(root);
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::colour::gap);
    ImGui::DockSpaceOverViewport(root, ImGui::GetMainViewport());
    ImGui::PopStyleColor();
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
        } else if (file_browser_.mode() == FileBrowser::Mode::Picture) {
            last_import_folder_ = file->parent_path();
            report_visibly(import_picture(*file));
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
    auto previews = EffectPreviews::create(*desc.renderer);
    if (!previews) {
        return previews.error();
    }
    return std::unique_ptr<Studio>(new Studio(std::make_unique<Impl>(
        desc, std::move(scene_renderer).value(), std::move(previews).value())));
}

void Studio::on_event(const platform::Event& event) { impl_->on_event(event); }
Result<ray::FrameInput> Studio::frame(ray::Extent extent, float seconds) {
    return impl_->frame(extent, seconds);
}
Document& Studio::document() { return impl_->document(); }
Document& Studio::edited_document() { return impl_->edited_document(); }
Status Studio::open(const std::filesystem::path& path) { return impl_->open(path); }
std::string Studio::title() const { return impl_->title(); }
bool Studio::should_close() const { return impl_->should_close(); }
bool Studio::animating() const { return impl_->animating(); }
bool Studio::playing() const { return impl_->playing(); }
const scene::Scene& Studio::shown_scene() const { return impl_->shown_scene(); }
const project::Project* Studio::project() const { return impl_->project(); }

} // namespace nf::editor
