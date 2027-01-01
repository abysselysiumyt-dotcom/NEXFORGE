// SPDX-License-Identifier: Apache-2.0
#include "panels/rig_panel.hpp"

#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

#include <array>
#include <tuple>

namespace nf::editor {
namespace {

using Mode = RigEditor::Mode;

void note(const char* text) {
    ImGui::PushTextWrapPos(0.0F);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
}

/// Two buttons beside each other.
float half_width() {
    return (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5F;
}

} // namespace

void RigPanel::draw(Document& document, ViewportPanel& viewport) {
    if (ImGui::Begin("Rig")) {
        RigEditor& rig = viewport.rig();
        rig.sync(document);
        if (!rig.object().valid()) {
            ui::empty_note(icon::bone, "Select a shape or a model to give it bones");
        } else {
            const std::string name = document.scene().name(document.scene().find(rig.object()));
            ImGui::PushFont(ui::bold(), 0.0F);
            ImGui::TextUnformatted(name.c_str());
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextDisabled("%zu bones, %zu points", rig.bones().size(), rig.point_count());

            const float gap = ui::px(4.0F);
            const float width = (ImGui::GetContentRegionAvail().x - gap * 2.0F) / 3.0F;
            for (const auto& [symbol, label, help, mode] :
                 {std::tuple{icon::bone, "Bones",
                             "Place the bones. The object is at rest meanwhile", Mode::Build},
                  std::tuple{icon::rotate, "Pose", "Turn the bones, which bends the object",
                             Mode::Pose},
                  std::tuple{icon::brush, "Paint", "Paint how strongly each place follows a bone",
                             Mode::Paint}}) {
                if (ui::text_button(symbol, label, help, rig.mode() == mode, width)) {
                    viewport.tell(rig.set_mode(document, mode));
                }
                if (mode != Mode::Paint) {
                    ImGui::SameLine(0.0F, gap);
                }
            }
            ImGui::Dummy({0.0F, ui::px(2.0F)});
            switch (rig.mode()) {
            case Mode::Build:
                draw_building(document, viewport);
                break;
            case Mode::Pose:
                draw_posing(document, viewport);
                break;
            case Mode::Paint:
                draw_brush(document, viewport);
                break;
            }
            draw_bones(document, rig);
        }
    }
    ImGui::End();
}

void RigPanel::draw_building(Document& document, ViewportPanel& viewport) {
    RigEditor& rig = viewport.rig();
    if (rig.bones().empty()) {
        if (ui::begin_card(icon::magic, "1. Add a skeleton")) {
            using scene::Skeleton;
            if (ui::text_button(icon::person, "Human",
                                "19 bones for somebody who stands and looks along the blue Z "
                                "axis. Finds the hands and feet by itself",
                                false, -0.001F)) {
                viewport.tell(rig.add_skeleton(document, Skeleton::Human));
            }
            if (ui::text_button(icon::animal, "Animal",
                                "14 bones for something with four legs, a neck and a tail", false,
                                -0.001F)) {
                viewport.tell(rig.add_skeleton(document, Skeleton::Animal));
            }
            if (ui::text_button(icon::chain, "Chain",
                                "Bones in a row along the longest side, for a rope, a tail, a "
                                "plant or a tentacle",
                                false, half_width())) {
                viewport.tell(rig.add_skeleton(document, Skeleton::Chain, links_));
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-0.001F);
            ImGui::SliderInt("##links", &links_, 1, 20, "%d bones", ImGuiSliderFlags_AlwaysClamp);
            if (ui::text_button(icon::bone, "One bone", "To build a skeleton of your own", false,
                                -0.001F)) {
                viewport.tell(rig.add_bone(document));
            }
            ui::end_card();
        }
    } else if (ui::begin_card(icon::bone, "1. Place the bones")) {
        note("Drag the round joints to where the object bends.");
        if (ui::text_button(icon::add, "Add bone",
                            "Continues the selected bone. Or press E in the 3D view, and click "
                            "where it should end",
                            false, half_width())) {
            viewport.tell(rig.add_bone(document));
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!rig.bone().valid());
        if (ui::text_button(icon::remove, "Remove", "Removes the selected bone. Key: Del", false,
                            -0.001F)) {
            viewport.tell(rig.remove_bone(document));
        }
        ImGui::EndDisabled();
        if (ui::text_button(icon::mirror, "Copy left to right",
                            "Makes bones whose names end in .R out of those that end in .L", false,
                            -0.001F)) {
            viewport.tell(rig.mirror_bones(document));
        }
        ImGui::Checkbox("Both sides", &rig.mirror);
        ImGui::SetItemTooltip("Joints of .L and .R bones move together");
        if (ui::text_button(icon::close, "Remove all bones", nullptr, false, -0.001F)) {
            viewport.tell(rig.remove_skeleton(document));
        }
        ui::end_card();
    }
    if (ui::begin_card(icon::subdivide, "2. Enough points?")) {
        note("An object can only bend where it has points.");
        const scene::Entity object = document.scene().find(rig.object());
        ImGui::BeginDisabled(!document.scene().shape(object));
        if (ui::text_button(icon::subdivide, "More points",
                            "Cuts every face into smaller ones. Press it two or three times for "
                            "a simple shape",
                            false, -0.001F)) {
            viewport.tell(rig.refine(document));
        }
        ImGui::EndDisabled();
        ui::end_card();
    }
    if (ui::begin_card(icon::link, "3. Bind")) {
        note(rig.bound() ? "Keep the weights and go on posing, or make new ones."
                         : "Connects the object with its bones.");
        ImGui::BeginDisabled(rig.bones().empty());
        if (rig.bound()) {
            if (ui::text_button(icon::check, "Done", "Keeps the weights. New bones have none yet",
                                true, half_width())) {
                viewport.tell(rig.set_mode(document, Mode::Pose));
            }
            ImGui::SameLine();
            if (ui::text_button(icon::magic, "New weights",
                                "Works out again which point follows which bone", false, -0.001F)) {
                viewport.tell(rig.bind(document));
            }
        } else if (ui::text_button(icon::magic, "Bind",
                                   "Works out which point follows which bone. You can paint over "
                                   "that later",
                                   true, -0.001F)) {
            viewport.tell(rig.bind(document));
        }
        ImGui::EndDisabled();
        ui::end_card();
    }
}

void RigPanel::draw_posing(Document& document, ViewportPanel& viewport) {
    RigEditor& rig = viewport.rig();
    if (ui::begin_card(icon::rotate, "Pose")) {
        note("Click a bone and drag the coloured rings. Press K to keep the pose on the "
             "timeline, move the playhead, and make the next one.");
        if (ui::text_button(icon::restart, "Rest pose", "Puts all bones back", false,
                            half_width())) {
            viewport.tell(rig.rest_pose(document));
        }
        ImGui::SameLine();
        if (ui::text_button(icon::key_add, "Key for all",
                            "Keeps the turn of every bone at this time of the timeline", false,
                            -0.001F)) {
            viewport.tell(document.add_keys(rig.bones(), {scene::Channel::Rotation}));
        }
        ui::end_card();
    }
}

void RigPanel::draw_brush(Document& document, ViewportPanel& viewport) {
    RigEditor& rig = viewport.rig();
    if (!ui::begin_card(icon::brush, "Brush")) {
        return;
    }
    using Brush = geometry::Brush::Mode;
    const float gap = ui::px(2.0F);
    for (const auto& [symbol, id, help, mode] :
         {std::tuple{icon::add, "add", "Add: follows the bone more", Brush::Add},
          std::tuple{icon::subtract, "subtract", "Subtract: follows the bone less. Or hold Ctrl",
                     Brush::Subtract},
          std::tuple{icon::fill, "set", "Set: goes to the value below", Brush::Set},
          std::tuple{icon::smooth, "smooth", "Smooth: evens out. Or hold Shift", Brush::Smooth}}) {
        if (ui::icon_button(
                {.icon = symbol, .id = id, .help = help, .active = rig.brush == mode})) {
            rig.brush = mode;
        }
        ImGui::SameLine(0.0F, gap);
    }
    ImGui::NewLine();
    const auto slider = [](const char* label, float& value, float low, float high,
                           const char* format, const char* help) {
        ui::row(label);
        ImGui::PushID(label);
        ImGui::SliderFloat("##slider", &value, low, high, format, ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("%s", help);
        ImGui::PopID();
    };
    slider("Radius", rig.radius, 5.0F, 300.0F, "%.0f", "Keys: [ and ]");
    slider("Strength", rig.strength, 0.01F, 1.0F, "%.2f", "How much one touch changes");
    if (rig.brush == Brush::Set) {
        slider("Value", rig.value, 0.0F, 1.0F, "%.2f", "0 is not at all, 1 is completely");
    }
    ImGui::Checkbox("Both sides", &rig.mirror);
    ImGui::SetItemTooltip("Left and right get the same. Needs bones with .L and .R, and an object "
                          "that is the same on both sides");
    ImGui::Checkbox("Through", &rig.through);
    ImGui::SetItemTooltip("Also paints what one does not see: the back of the object");

    // What the colours mean.
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ui::px(8.0F);
    constexpr std::array colours{IM_COL32(20, 30, 240, 255), IM_COL32(20, 220, 240, 255),
                                 IM_COL32(40, 235, 40, 255), IM_COL32(245, 235, 30, 255),
                                 IM_COL32(240, 30, 20, 255)};
    for (std::size_t i = 0; i + 1 < colours.size(); ++i) {
        const float part = width / static_cast<float>(colours.size() - 1);
        const float x = low.x + part * static_cast<float>(i);
        ImGui::GetWindowDrawList()->AddRectFilledMultiColor({x, low.y}, {x + part, low.y + height},
                                                            colours.at(i), colours.at(i + 1),
                                                            colours.at(i + 1), colours.at(i));
    }
    ImGui::Dummy({width, height});
    ImGui::TextDisabled("Not at all");
    const char* most = "Completely";
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x -
                         ImGui::CalcTextSize(most).x);
    ImGui::TextDisabled("%s", most);

    if (ui::text_button(icon::smooth, "Smooth all", "Evens out the weights of all bones", false,
                        half_width())) {
        viewport.tell(rig.smooth_all(document));
    }
    ImGui::SameLine();
    if (ui::text_button(icon::magic, "Begin again", "Works out all weights anew, as Bind does",
                        false, -0.001F)) {
        viewport.tell(rig.bind(document));
    }
    ui::end_card();
}

void RigPanel::draw_bones(Document& document, const RigEditor& rig) {
    if (rig.bones().empty()) {
        return;
    }
    if (!ui::begin_card(icon::hierarchy, "All bones")) {
        return;
    }
    const scene::Scene& scene = document.scene();
    scene::EntityId chosen;
    for (const scene::EntityId id : rig.bones()) {
        const scene::Entity bone = scene.find(id);
        int depth = 0;
        for (scene::Entity e = scene.parent(bone); e != scene::Entity{} && scene.components(e).bone;
             e = scene.parent(e)) {
            ++depth;
        }
        ImGui::PushID(id.to_string().c_str());
        const float indent = ui::px(10.0F) * static_cast<float>(std::min(depth, 8));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
        const bool current = rig.bone() == id;
        if (ImGui::Selectable(scene.name(bone).c_str(), current)) {
            chosen = id;
        }
        if (current && shown_bone_ != id) {
            shown_bone_ = id;
            ImGui::SetScrollHereY(0.5F);
        }
        ImGui::PopID();
    }
    ui::end_card();
    if (chosen.valid()) {
        document.select(chosen);
        shown_bone_ = chosen;
    }
}

} // namespace nf::editor
