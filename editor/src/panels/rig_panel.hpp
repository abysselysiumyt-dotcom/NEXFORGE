// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"
#include "nexforge/editor/rig_editor.hpp"

namespace nf::editor {

class ViewportPanel;

/// Everything about the bones of the selected object, step by step.
class RigPanel {
  public:
    void draw(Document& document, ViewportPanel& viewport);

  private:
    void draw_building(Document& document, ViewportPanel& viewport);
    void draw_posing(Document& document, ViewportPanel& viewport);
    void draw_brush(Document& document, ViewportPanel& viewport);
    void draw_bones(Document& document, const RigEditor& rig);

    int links_ = 4;
    scene::EntityId shown_bone_; ///< To scroll to it once when it is selected.
};

} // namespace nf::editor
