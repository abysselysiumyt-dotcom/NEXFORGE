// SPDX-License-Identifier: Apache-2.0
#include "panels/effects_panel.hpp"

#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/project/project.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <system_error>

namespace nf::editor {

namespace fs = std::filesystem;

namespace {

void draw_heading(const char* text) {
    ImGui::Dummy({0.0F, ui::px(2.0F)});
    ImGui::TextDisabled("%s", text);
}

/// Places tiles in rows that end at `right`. Call before each one after the first.
void next_tile(float width, float gap, float right) {
    if (ImGui::GetItemRectMax().x + gap + width <= right) {
        ImGui::SameLine(0.0F, gap);
    }
}

/// A scene with one emitter, to make its picture. One that follows another needs that as well, if
/// only to know where to begin.
scene::Scene scene_with(const scene::ParticlesComponent& particles,
                        const scene::ParticlesComponent* source, const std::string& source_name) {
    scene::Scene scene;
    const scene::Entity group = scene.create("Picture");
    const auto add = [&](const std::string& name, scene::ParticlesComponent shown, bool visible) {
        shown.enabled = true;
        for (scene::ParticleModule& module : shown.modules) {
            const bool draws = scene::info_of(module.type).group == scene::ModuleGroup::Render;
            module.enabled = module.enabled && (visible || !draws);
        }
        scene::Components components;
        components.particles = std::move(shown);
        // It was valid in the document.
        (void)scene.set_components(scene.create(name, group), components);
    };
    if (source != nullptr) {
        add(source_name, *source, false);
    }
    add("Emitter", particles, true);
    return scene;
}

/// The emitter that another one follows, if it is there.
const scene::ParticlesComponent* source_of(const scene::Scene& scene, scene::Entity emitter) {
    const auto& particles = scene.components(emitter).particles;
    const scene::ParticleModule* follows = particles->find(scene::ModuleType::SpawnFromOther);
    if (follows != nullptr) {
        for (const scene::Entity other : scene.children(scene.parent(emitter))) {
            if (const auto& from = scene.components(other).particles;
                from && other != emitter && scene.name(other) == follows->source) {
                return &*from;
            }
        }
    }
    return nullptr;
}

void report_problem(const Status& status) {
    if (!status) {
        log::error("studio", status.error());
    }
}

} // namespace

void draw_picture(std::optional<ray::TextureHandle> texture, ImVec2 low, ImVec2 high,
                  const char* symbol) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    if (texture) {
        // Whole and not stretched, on the same colour that it has behind it.
        const Vec3 behind = srgb_from_linear({0.020F, 0.024F, 0.036F});
        list.AddRectFilled(low, high, ui::packed({behind.x, behind.y, behind.z, 1.0F}),
                           ui::px(6.0F));
        const ImVec2 size{high.x - low.x, high.y - low.y};
        const float width = std::min(size.x, size.y * EffectPreviews::aspect);
        const float height = width / EffectPreviews::aspect;
        low = {low.x + (size.x - width) * 0.5F, low.y + (size.y - height) * 0.5F};
        high = {low.x + width, low.y + height};
        list.AddImageRounded(ImTextureRef(ImGuiLayer::texture_id(*texture)), low, high, {0, 0},
                             {1, 1}, IM_COL32_WHITE, ui::px(6.0F));
        return;
    }
    list.AddRectFilled(low, high, ui::packed(ui::colour::field), ui::px(6.0F));
    const float large = ImGui::GetFontSize() * 1.8F;
    const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(large, FLT_MAX, 0.0F, symbol);
    list.AddText(ImGui::GetFont(), large,
                 {(low.x + high.x - text.x) * 0.5F, (low.y + high.y - text.y) * 0.5F},
                 ui::packed(ui::colour::symbol), symbol);
}

std::uint64_t version_of(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    const auto size = fs::file_size(file, error);
    return error ? 0
                 : static_cast<std::uint64_t>(time.time_since_epoch().count()) * 31U +
                       static_cast<std::uint64_t>(size);
}

void draw_effect_tile(EffectPreviews& previews, const EffectSource& source, std::uint64_t version,
                      ImVec2 size, bool own) {
    const ImVec2 low = ImGui::GetItemRectMin();
    const bool hovered = ImGui::IsItemHovered();
    const std::string key = source.key();
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(effect_payload, key.data(), key.size());
        ImGui::Text("%s  %s", icon::fire, source.name().c_str());
        ImGui::EndDragDropSource();
    } else {
        ImGui::SetItemTooltip("%s\n%s, or drag it to a place in the viewport\nRight click for more",
                              source.name().c_str(),
                              own ? "Double click to open it" : "Click to add it");
    }
    const auto texture =
        previews.show(key, version, hovered, [&source]() -> std::optional<scene::Scene> {
            auto scene = source.load();
            if (!scene) {
                log::warning("studio", "{}", scene.error().message);
                return std::nullopt;
            }
            return std::move(scene).value();
        });
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 high{low.x + size.x, low.y + size.y};
    list.AddRectFilled(low, high, ui::packed(hovered ? ui::colour::hover : ui::colour::card),
                       ui::px(8.0F));
    const float edge = ui::px(4.0F);
    const float text = ImGui::GetTextLineHeight() + ui::px(8.0F);
    draw_picture(texture, {low.x + edge, low.y + edge}, {high.x - edge, high.y - text},
                 source.ready_made ? icon_of(*source.ready_made) : icon::fire);
    const std::string name = source.name();
    const float space = size.x - edge * 2.0F;
    const float width = std::min(ImGui::CalcTextSize(name.c_str()).x, space);
    ui::fitted_text(list, {low.x + (size.x - width) * 0.5F, high.y - text + ui::px(4.0F)}, space,
                    ui::packed(ui::colour::text), name.c_str());
}

void EffectsPanel::scan(const fs::path& folder) {
    folder_ = folder;
    own_.clear();
    std::error_code error;
    if (folder.empty()) {
        return;
    }
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end;
         it.increment(error)) {
        if (display_path(it->path().filename()).starts_with('.')) {
            it.disable_recursion_pending(); // Such as the trash.
        } else if (it->path().extension() == fs::path(scene::effect_file_extension)) {
            own_.push_back({{std::nullopt, it->path()}, version_of(it->path())});
        }
    }
    std::ranges::sort(own_, {}, [](const Own& own) { return own.source.name(); });
}

std::optional<EffectsPanel::Request>
EffectsPanel::draw(EffectPreviews& previews, const fs::path& folder,
                   const std::optional<std::string>& selected) {
    std::optional<Request> request;
    using Kind = Request::Kind;
    if (ImGui::Begin("Nex Particles")) {
        seconds_until_scan_ -= ImGui::GetIO().DeltaTime;
        if (seconds_until_scan_ <= 0.0F || folder != folder_) {
            seconds_until_scan_ = 1.0F;
            scan(folder);
        }
        if (ui::text_button(icon::add, "New effect",
                            "A file with one plain emitter, to build your own", true)) {
            request = Request{Kind::New};
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!selected || folder.empty());
        if (ui::text_button(icon::save, "Save as effect",
                            "Keeps the selected effect as a file, to use it again")) {
            open_save_ = true;
            save_name_ = selected.value_or("");
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ui::text_button(icon::restart, "Restart", "Lets all effects begin again")) {
            request = Request{Kind::Restart};
        }
        if (ImGui::BeginChild("library")) {
            const ImVec2 size{ui::px(112.0F), ui::px(100.0F)};
            const float gap = ui::px(8.0F);
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            const auto draw_own = [&] {
                draw_heading("My effects");
                if (own_.empty()) {
                    ImGui::PushTextWrapPos(0.0F);
                    ImGui::TextUnformatted(folder.empty()
                                               ? "Open a project to keep effects of your own."
                                               : "None yet. Click \"New effect\", or right click a "
                                                 "template and choose \"New effect from this\".");
                    ImGui::PopTextWrapPos();
                }
                for (std::size_t i = 0; i < own_.size(); ++i) {
                    const Own& own = own_[i];
                    if (i > 0) {
                        next_tile(size.x, gap, right);
                    }
                    ImGui::PushID(own.source.key().c_str());
                    ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav);
                    if (ImGui::IsItemHovered() &&
                        ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        request = Request{Kind::Open, own.source};
                    }
                    draw_effect_tile(previews, own.source, own.version, size, true);
                    if (ImGui::BeginPopupContextItem("menu")) {
                        if (ImGui::MenuItem("Open")) {
                            request = Request{Kind::Open, own.source};
                        }
                        if (ImGui::MenuItem("Add to the scene")) {
                            request = Request{Kind::Add, own.source};
                        }
                        if (ImGui::MenuItem("Delete...")) {
                            to_delete_ = own.source;
                            open_delete_ = true;
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
            };
            // What the user made comes first, but not before there is any.
            if (!own_.empty()) {
                draw_own();
            }
            draw_heading("Templates");
            for (const scene::Effect effect : scene::all_effects) {
                const EffectSource source{effect, {}};
                if (effect != scene::all_effects.front()) {
                    next_tile(size.x, gap, right);
                }
                ImGui::PushID(scene::name_of(effect));
                if (ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav)) {
                    request = Request{Kind::Add, source};
                }
                draw_effect_tile(previews, source, 1, size, false);
                if (ImGui::BeginPopupContextItem("menu")) {
                    if (ImGui::MenuItem("Add to the scene")) {
                        request = Request{Kind::Add, source};
                    }
                    if (ImGui::MenuItem("New effect from this", nullptr, false, !folder.empty())) {
                        request = Request{Kind::New, source};
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (own_.empty()) {
                draw_own();
            }
        }
        ImGui::EndChild();
        if (auto save = draw_save_dialog()) {
            request = std::move(save);
        }
        if (auto gone = draw_delete_dialog()) {
            request = std::move(gone);
        }
    }
    ImGui::End();
    return request;
}

std::optional<EffectsPanel::Request> EffectsPanel::draw_save_dialog() {
    constexpr const char* title = "Save as effect###save effect";
    std::optional<Request> request;
    if (std::exchange(open_save_, false)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return request;
    }
    ImGui::TextUnformatted("Name of the effect");
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22.0F);
    const bool enter =
        ImGui::InputText("##name", &save_name_,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const auto problem = project::file_name_problem(save_name_);
    const bool exists =
        std::ranges::any_of(own_, [&](const Own& own) { return own.source.name() == save_name_; });
    ImGui::TextDisabled("%s", problem  ? problem->c_str()
                              : exists ? "This replaces the effect with the same name"
                                       : "It goes into the folder \"effects\" of the project");
    ImGui::BeginDisabled(problem.has_value());
    if ((ImGui::Button(exists ? "Replace" : "Save") || enter) && !problem) {
        request = Request{Request::Kind::Save, {}, save_name_};
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return request;
}

std::optional<EffectsPanel::Request> EffectsPanel::draw_delete_dialog() {
    constexpr const char* title = "Delete effect###delete effect";
    std::optional<Request> request;
    if (std::exchange(open_delete_, false)) {
        ImGui::OpenPopup(title);
    }
    if (!to_delete_) {
        return request; // Before the next line, which would move whatever window comes next.
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return request;
    }
    ImGui::Text("Delete \"%s\"? It goes into the\nhidden folder .trash of the project. Scenes that "
                "use it show nothing there.",
                to_delete_->name().c_str());
    if (ImGui::Button("Delete")) {
        request = Request{Request::Kind::Delete, *to_delete_};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return request;
}

void EmittersPanel::draw_add_menu(Document& document, scene::EntityId effect) {
    if (!ImGui::BeginPopup("add emitter")) {
        return;
    }
    const auto add = [&](const char* name, const scene::ParticlesComponent& particles,
                         const scene::Transform& place) {
        scene::Components components;
        components.particles = particles;
        // Names tell emitters apart when one begins at the particles of another.
        std::string own = name;
        const scene::Scene& scene = document.scene();
        const auto taken = [&] {
            return std::ranges::any_of(
                scene.children(scene.find(effect)),
                [&](scene::Entity other) { return scene.name(other) == own; });
        };
        for (int number = 2; taken(); ++number) {
            own = std::format("{} {}", name, number);
        }
        const auto created = document.create(own, components, effect, place);
        report_problem(created ? Status() : created.error());
    };
    if (ImGui::MenuItem((std::string(icon::add) + "   Plain").c_str())) {
        add("Emitter", {}, {});
    }
    ImGui::Separator();
    for (const scene::Effect from : scene::all_effects) {
        const auto emitters = scene::emitters_of(from);
        const std::string label = std::string(icon_of(from)) + "   " + scene::name_of(from);
        if (emitters.size() == 1) {
            if (ImGui::MenuItem(label.c_str())) {
                add(emitters[0].name, emitters[0].particles, emitters[0].place);
            }
        } else if (ImGui::BeginMenu(label.c_str())) {
            for (const scene::EffectEmitter& emitter : emitters) {
                if (ImGui::MenuItem(emitter.name)) {
                    add(emitter.name, emitter.particles, emitter.place);
                }
            }
            ImGui::EndMenu();
        }
    }
    ImGui::EndPopup();
}

std::function<void()> EmittersPanel::draw_emitter(Document& document, EffectPreviews& previews,
                                                  ModuleStack& stack, scene::EntityId id,
                                                  scene::EntityId root) {
    std::function<void()> action;
    const scene::Entity emitter = document.scene().find(id);
    const scene::ParticlesComponent particles = *document.scene().components(emitter).particles;
    const bool chosen = document.is_selected(id);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::colour::card);
    ImGui::PushStyleColor(ImGuiCol_Border, chosen ? ui::colour::accent : ui::colour::hover);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::px(8.0F));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, ui::px(chosen ? 2.0F : 1.0F));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::px(8.0F), ui::px(7.0F)});
    if (ImGui::BeginChild("emitter", {ui::px(218.0F), 0.0F},
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                              ImGuiChildFlags_AlwaysAutoResize)) {
        const float width = ImGui::GetContentRegionAvail().x;
        const auto menu = [&] {
            if (ImGui::MenuItem("Rename")) {
                renamed_ = id;
                name_ = document.scene().name(emitter);
            }
            if (ImGui::MenuItem("Duplicate")) {
                action = [&document, id] {
                    const auto copy = document.duplicate(id);
                    report_problem(copy ? Status() : copy.error());
                };
            }
            if (ImGui::MenuItem("Delete", nullptr, false, root != id)) {
                action = [&document, id, root] {
                    report_problem(document.destroy(id));
                    document.select(root);
                };
            }
        };
        if (renamed_ == id) {
            ImGui::SetNextItemWidth(-0.001F);
            if (ImGui::IsWindowAppearing() || !ImGui::IsAnyItemActive()) {
                ImGui::SetKeyboardFocusHere();
            }
            const bool enter = ImGui::InputText("##name", &name_,
                                                ImGuiInputTextFlags_EnterReturnsTrue |
                                                    ImGuiInputTextFlags_AutoSelectAll);
            if (enter || ImGui::IsItemDeactivated()) {
                renamed_ = {};
                if (!name_.empty() && !ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                    action = [&document, id, name = name_] {
                        report_problem(document.rename(id, name));
                    };
                }
            }
        } else {
            ImGui::PushFont(ui::bold(), 0.0F);
            ImGui::AlignTextToFramePadding();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ui::fitted_text(*ImGui::GetWindowDrawList(),
                            {at.x, at.y + ImGui::GetStyle().FramePadding.y}, width - ui::px(56.0F),
                            ui::packed(particles.enabled ? ui::colour::text : ui::colour::quiet),
                            document.scene().name(emitter).c_str());
            ImGui::PopFont();
            if (ImGui::InvisibleButton("title", {width - ui::px(54.0F), ui::px(25.0F)})) {
                action = [&document, id] { document.select(id); };
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                renamed_ = id;
                name_ = document.scene().name(emitter);
            }
            if (ImGui::BeginPopupContextItem("menu")) {
                menu();
                ImGui::EndPopup();
            }
            ImGui::SameLine(0.0F, 0.0F);
            if (ui::icon_button({.icon = particles.enabled ? icon::visible : icon::hidden,
                                 .id = "enabled",
                                 .help = particles.enabled ? "Switch it off" : "Switch it on",
                                 .size = 25.0F})) {
                action = [&document, id, on = !particles.enabled] {
                    scene::Components components =
                        document.scene().components(document.scene().find(id));
                    components.particles->enabled = on;
                    report_problem(document.set_components(id, components));
                };
            }
            ImGui::SameLine(0.0F, 0.0F);
            if (ui::icon_button(
                    {.icon = icon::more, .id = "more", .help = "More", .size = 25.0F})) {
                ImGui::OpenPopup("more menu");
            }
            if (ImGui::BeginPopup("more menu")) {
                menu();
                ImGui::EndPopup();
            }
        }
        const ImVec2 low = ImGui::GetCursorScreenPos();
        const ImVec2 high{low.x + width, low.y + ui::px(92.0F)};
        if (ImGui::InvisibleButton("picture", {width, ui::px(92.0F)})) {
            action = [&document, id] { document.select(id); };
        }
        const scene::ParticlesComponent* source = source_of(document.scene(), emitter);
        const std::uint64_t version =
            version_of(particles) + (source != nullptr ? version_of(*source) * 31U : 0U);
        const auto texture = previews.show(
            "emitter/" + id.to_string(), version, chosen || ImGui::IsItemHovered(), [&] {
                const auto* follows = particles.find(scene::ModuleType::SpawnFromOther);
                return std::optional(
                    scene_with(particles, source, follows != nullptr ? follows->source : ""));
            });
        draw_picture(texture, low, high, icon::fire);
        if (!particles.enabled) {
            ImGui::GetWindowDrawList()->AddRectFilled(
                low, high, ui::packed(ui::faded(ui::colour::card, 0.75F)), ui::px(6.0F));
        }
        ImGui::Dummy({0.0F, ui::px(2.0F)});
        stack.draw_rows(document, id);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return action;
}

EmittersPanel::Wish EmittersPanel::draw(Document& document, EffectPreviews& previews,
                                        ModuleStack& stack, const std::string& file) {
    const std::uint64_t before = document.revision();
    Wish wish;
    if (ImGui::Begin("System")) {
        const scene::Scene& scene = document.scene();
        scene::Entity effect = scene::effect_around(scene, scene.find(document.selection()));
        if (!file.empty() && effect == scene::Entity{} && !scene.children({}).empty()) {
            effect = scene.children({}).front(); // It is all there is.
        }
        if (effect == scene::Entity{}) {
            ui::empty_note(icon::fire,
                           "Double click one of your effects below to work on it. Or select an "
                           "effect in the scene.");
            ImGui::End();
            return wish;
        }
        const scene::EntityId root = scene.id(effect);
        ImGui::AlignTextToFramePadding();
        if (!file.empty()) {
            if (ui::icon_button({.icon = icon::previous,
                                 .id = "close",
                                 .help = "Back to the scene. The effect is saved"})) {
                wish.close = true;
            }
            ImGui::SameLine();
        }
        ImGui::PushFont(ui::bold(), 0.0F);
        ImGui::TextUnformatted(file.empty() ? scene.name(effect).c_str() : file.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled(file.empty() ? "in this scene" : "a file, saved by itself");
        ImGui::SameLine();
        if (ui::text_button(icon::add, "Add emitter", "A plain one, or a part of a template")) {
            ImGui::OpenPopup("add emitter");
        }
        draw_add_menu(document, root);
        ImGui::SameLine();
        if (ui::text_button(icon::restart, "Restart", "Lets the effect begin again")) {
            wish.restart = true;
        }

        // What a click does is done after drawing, since it changes the list.
        std::function<void()> action;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::colour::gap);
        if (ImGui::BeginChild("emitters", {0.0F, 0.0F}, ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            // Lines like on paper, so that one sees it move.
            ImDrawList& list = *ImGui::GetWindowDrawList();
            const ImVec2 low = ImGui::GetWindowPos();
            const ImVec2 size = ImGui::GetWindowSize();
            const float step = ui::px(24.0F);
            for (float x = std::fmod(-ImGui::GetScrollX(), step); x < size.x; x += step) {
                list.AddLine({low.x + x, low.y}, {low.x + x, low.y + size.y},
                             ui::packed(ui::colour::bar));
            }
            for (float y = std::fmod(-ImGui::GetScrollY(), step); y < size.y; y += step) {
                list.AddLine({low.x, low.y + y}, {low.x + size.x, low.y + y},
                             ui::packed(ui::colour::bar));
            }
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
                ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseDelta.x);
                ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
            }
            ImGui::SetCursorPos({ui::px(10.0F), ui::px(10.0F)});
            bool first = true;
            std::vector<scene::EntityId> emitters;
            for (const scene::Entity emitter : scene::emitters_in(scene, effect)) {
                emitters.push_back(scene.id(emitter));
            }
            for (const scene::EntityId id : emitters) {
                if (!std::exchange(first, false)) {
                    ImGui::SameLine(0.0F, ui::px(12.0F));
                }
                ImGui::PushID(id.to_string().c_str());
                if (auto wanted = draw_emitter(document, previews, stack, id, root)) {
                    action = std::move(wanted);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        if (action) {
            action();
        }
        wish.restart |= document.revision() != before;
    }
    ImGui::End();
    return wish;
}

} // namespace nf::editor
