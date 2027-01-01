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
#include <bit>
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

/// A scene with one emitter, to make its picture.
scene::Scene scene_with(const scene::ParticlesComponent& particles) {
    scene::Scene scene;
    const scene::Entity entity = scene.create("Emitter");
    scene::Components components;
    components.particles = particles;
    components.particles->enabled = true;
    (void)scene.set_components(entity, components); // It was valid in the document.
    return scene;
}

std::uint64_t version_of(const scene::ParticlesComponent& particles) {
    std::uint64_t hash = static_cast<std::uint64_t>(particles.look) + 1;
    const auto mix = [&hash](std::uint64_t value) {
        hash = (hash ^ value) * 0x100000001B3ULL;
        hash ^= hash >> 29U;
    };
    const auto number = [&mix](float value) { mix(std::bit_cast<std::uint32_t>(value)); };
    for (const scene::ParticleNumber& known : scene::particle_numbers()) {
        number(particles.*known.value);
    }
    for (const scene::ParticleColour& known : scene::particle_colours()) {
        const Vec3 colour = particles.*known.value;
        number(colour.x);
        number(colour.y);
        number(colour.z);
    }
    number(particles.area.x);
    number(particles.area.y);
    number(particles.area.z);
    mix((particles.repeat ? 1U : 0U) + (particles.ground ? 2U : 0U));
    if (particles.picture) {
        mix(particles.picture->low);
        mix(particles.picture->high);
    }
    return hash;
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
        ImGui::SetItemTooltip("%s\nClick to add it, or drag it to a place in the viewport%s",
                              source.name().c_str(), own ? "\nRight click for more" : "");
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
        if (it->path().extension() == fs::path(scene::effect_file_extension)) {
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
        if (ui::text_button(icon::add, "New effect", "An empty one, to build your own", true)) {
            request = Request{Kind::New};
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!selected || folder.empty());
        if (ui::text_button(icon::save, "Save as template",
                            "Keeps the selected effect in the project, to use it again")) {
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
                    ImGui::TextUnformatted(
                        folder.empty() ? "Open a project to keep effects of your own."
                                       : "None yet. Select an effect in the scene and click "
                                         "\"Save as template\".");
                    ImGui::PopTextWrapPos();
                }
                for (std::size_t i = 0; i < own_.size(); ++i) {
                    const Own& own = own_[i];
                    if (i > 0) {
                        next_tile(size.x, gap, right);
                    }
                    ImGui::PushID(own.source.key().c_str());
                    if (ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav)) {
                        request = Request{Kind::Add, own.source};
                    }
                    draw_effect_tile(previews, own.source, own.version, size, true);
                    if (ImGui::BeginPopupContextItem("menu")) {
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
    constexpr const char* title = "Save as template###save effect";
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
    ImGui::TextUnformatted("Name of the template");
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
                              : exists ? "This replaces the template with the same name"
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
    constexpr const char* title = "Delete template###delete effect";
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
    ImGui::Text("Delete \"%s\"? This cannot be undone.\nEffects that are already in a scene stay.",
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
        const auto created = document.create(name, components, effect, place);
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

bool EmittersPanel::draw(Document& document, EffectPreviews& previews) {
    const std::uint64_t before = document.revision();
    bool restart = false;
    if (ImGui::Begin("Emitters")) {
        const scene::Scene& scene = document.scene();
        const scene::Entity effect = scene::effect_around(scene, scene.find(document.selection()));
        if (effect == scene::Entity{}) {
            ui::empty_note(icon::fire, "Select an effect to see the emitters it is made of, or "
                                       "begin one with \"New effect\".");
            ImGui::End();
            return false;
        }
        const scene::EntityId root = scene.id(effect);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(scene.name(effect).c_str());
        ImGui::SameLine();
        if (ui::text_button(icon::add, "Add emitter", "A plain one, or a part of a template")) {
            ImGui::OpenPopup("add emitter");
        }
        draw_add_menu(document, root);

        // What a click does is done after drawing, since it changes the list.
        std::function<void()> action;
        if (ImGui::BeginChild("emitters", {0.0F, 0.0F}, ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            const ImVec2 size{ui::px(150.0F), ui::px(148.0F)};
            const float edge = ui::px(6.0F);
            bool first = true;
            for (const scene::Entity emitter : scene::emitters_in(scene, effect)) {
                const scene::EntityId id = scene.id(emitter);
                const scene::ParticlesComponent particles = *scene.components(emitter).particles;
                if (!std::exchange(first, false)) {
                    ImGui::SameLine(0.0F, ui::px(8.0F));
                }
                ImGui::PushID(id.to_string().c_str());
                const ImVec2 low = ImGui::GetCursorScreenPos();
                const ImVec2 high{low.x + size.x, low.y + size.y};
                ImGui::SetNextItemAllowOverlap();
                if (ImGui::InvisibleButton("emitter", size)) {
                    action = [&document, id] { document.select(id); };
                }
                const bool hovered = ImGui::IsItemHovered();
                const auto menu = [&] {
                    if (ImGui::MenuItem("Duplicate")) {
                        action = [&document, id] {
                            const auto copy = document.duplicate(id);
                            report_problem(copy ? Status() : copy.error());
                        };
                    }
                    if (ImGui::MenuItem("Delete")) {
                        action = [&document, id, root] {
                            report_problem(document.destroy(id));
                            document.select(root != id ? root : scene::EntityId{});
                        };
                    }
                };
                if (ImGui::BeginPopupContextItem("menu")) {
                    menu();
                    ImGui::EndPopup();
                }
                ImDrawList& list = *ImGui::GetWindowDrawList();
                const bool chosen = document.is_selected(id);
                list.AddRectFilled(low, high,
                                   ui::packed(hovered ? ui::colour::hover : ui::colour::card),
                                   ui::px(8.0F));
                if (chosen) {
                    list.AddRect(low, high, ui::packed(ui::colour::accent), ui::px(8.0F),
                                 ui::px(2.0F));
                }
                const float line = ImGui::GetTextLineHeight();
                const float bar = line + ui::px(12.0F);
                ui::fitted_text(
                    list, {low.x + edge + ui::px(2.0F), low.y + ui::px(7.0F)},
                    size.x - ui::px(62.0F),
                    ui::packed(particles.enabled ? ui::colour::text : ui::colour::quiet),
                    scene.name(emitter).c_str());
                const float bottom = high.y - line - ui::px(9.0F);
                const auto texture = previews.show(
                    "emitter/" + id.to_string(), version_of(particles), chosen || hovered,
                    [&particles] { return std::optional(scene_with(particles)); });
                draw_picture(texture, {low.x + edge, low.y + bar}, {high.x - edge, bottom},
                             icon::fire);
                if (!particles.enabled) {
                    list.AddRectFilled({low.x + edge, low.y + bar}, {high.x - edge, bottom},
                                       ui::packed(ui::faded(ui::colour::card, 0.75F)),
                                       ui::px(6.0F));
                }
                const std::string facts =
                    particles.rate > 0.0F
                        ? std::format("{:.0f} per s, {:.1f} s", particles.rate, particles.lifetime)
                        : std::format("{:.0f} at once, {:.1f} s", particles.burst,
                                      particles.lifetime);
                ui::fitted_text(list, {low.x + edge + ui::px(2.0F), bottom + ui::px(4.0F)},
                                size.x - edge * 2.0F, ui::packed(ui::colour::quiet), facts.c_str());
                ImGui::SetCursorScreenPos({high.x - ui::px(54.0F), low.y + ui::px(3.0F)});
                if (ui::icon_button({.icon = particles.enabled ? icon::visible : icon::hidden,
                                     .id = "enabled",
                                     .help = particles.enabled ? "Switch it off" : "Switch it on",
                                     .size = 24.0F})) {
                    action = [&document, id, on = !particles.enabled] {
                        scene::Components components =
                            document.scene().components(document.scene().find(id));
                        components.particles->enabled = on;
                        report_problem(document.set_components(id, components));
                    };
                }
                ImGui::SameLine(0.0F, 0.0F);
                if (ui::icon_button(
                        {.icon = icon::more, .id = "more", .help = "More", .size = 24.0F})) {
                    ImGui::OpenPopup("more menu");
                }
                if (ImGui::BeginPopup("more menu")) {
                    menu();
                    ImGui::EndPopup();
                }
                // The next tile goes beside this one, and not beside its buttons.
                ImGui::SetCursorScreenPos(low);
                ImGui::Dummy(size);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (action) {
            action();
        }
        restart = document.revision() != before;
    }
    ImGui::End();
    return restart;
}

} // namespace nf::editor
