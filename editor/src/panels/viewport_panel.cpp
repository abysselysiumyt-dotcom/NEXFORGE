// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"
#include "panels/panels.hpp"

#include <imgui.h>

namespace nf::editor {

ViewportPanel::~ViewportPanel() {
    if (texture_ != ray::TextureHandle{}) {
        (void)renderer_.destroy_texture(texture_);
    }
}

Status ViewportPanel::draw() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    shown_ = ImGui::Begin("Viewport");
    ImGui::PopStyleVar();
    focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    Status status;
    const ImVec2 available = ImGui::GetContentRegionAvail();
    if (available.x < 1.0F || available.y < 1.0F) {
        shown_ = false;
    }
    if (shown_) {
        const ray::Extent wanted{static_cast<std::uint32_t>(available.x),
                                 static_cast<std::uint32_t>(available.y)};
        if (wanted != extent_ || texture_ == ray::TextureHandle{}) {
            const auto created = renderer_.create_render_texture(wanted);
            if (created) {
                if (texture_ != ray::TextureHandle{}) {
                    status = renderer_.destroy_texture(texture_);
                }
                texture_ = created.value();
                extent_ = wanted;
            } else {
                status = created.error();
                shown_ = false;
            }
        }
    }
    if (shown_) {
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const ImVec2 size{static_cast<float>(extent_.width), static_cast<float>(extent_.height)};
        ImGui::Image(ImTextureRef(ImGuiLayer::texture_id(texture_)), size);
        // An invisible button keeps a drag going when the mouse leaves the panel.
        ImGui::SetCursorScreenPos(corner);
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("view", size,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        move_camera(size.y);

        const float margin = ImGui::GetStyle().WindowPadding.x;
        ImGui::GetWindowDrawList()->AddText(
            {corner.x + margin, corner.y + size.y - ImGui::GetTextLineHeight() - margin},
            ImGui::GetColorU32(ImGuiCol_Text, 0.55F),
            "Right drag: orbit    Shift + right drag: pan    Wheel: zoom    F: focus");
    }
    ImGui::End();
    return status;
}

void ViewportPanel::move_camera(float height) {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0F) {
        camera_.zoom(io.MouseWheel);
    }
    if (!ImGui::IsItemActive()) {
        return;
    }
    const float right = io.MouseDelta.x / height;
    const float down = io.MouseDelta.y / height;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
        (ImGui::IsMouseDown(ImGuiMouseButton_Right) && io.KeyShift)) {
        camera_.pan(right, down);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        // The full height of the panel turns by half a circle.
        camera_.orbit(-right * radians(180.0F), down * radians(180.0F));
    }
}

void ViewportPanel::focus_on(const Document& document, scene::EntityId id) {
    const scene::Entity entity = document.scene().find(id);
    if (entity != scene::Entity{}) {
        camera_.set_target(transform_point(document.scene().world_matrix(entity), {}));
    }
}

std::optional<ray::OffscreenView> ViewportPanel::view(std::span<const ray::DrawItem> draws) const {
    if (!shown_) {
        return std::nullopt;
    }
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    return ray::OffscreenView{
        texture_, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), draws};
}

} // namespace nf::editor
