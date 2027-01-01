// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "effect_previews.hpp"
#include "effect_source.hpp"
#include "nexforge/editor/document.hpp"
#include "panels/module_stack.hpp"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Drags an effect, given as the key of an EffectSource.
inline constexpr const char* effect_payload = "NEXFORGE_EFFECT";

/// Draws a preview, or a symbol until that is ready.
void draw_picture(std::optional<ray::TextureHandle> texture, ImVec2 low, ImVec2 high,
                  const char* symbol);
/// Draws the last item as a picture of an effect with its name below, and lets it be dragged.
/// Give the size of the whole tile.
void draw_effect_tile(EffectPreviews& previews, const EffectSource& source, std::uint64_t version,
                      ImVec2 size, bool own);
/// Changes when the file does.
[[nodiscard]] std::uint64_t version_of(const std::filesystem::path& file);

/// The library of the Nex Particle System: templates, and the effects of the project.
class EffectsPanel {
  public:
    struct Request {
        enum class Kind {
            Restart,
            New, ///< A file, from `source` or empty.
            Add,
            Open,
            Save,
            Delete
        } kind;
        EffectSource source = {}; ///< For all but Restart and Save.
        std::string name = {};    ///< For Save.
    };

    /// `folder` is the one of the project, whose effects are shown. Empty without a project.
    /// `selected` is the name of the effect that could be saved, if there is any.
    [[nodiscard]] std::optional<Request> draw(EffectPreviews& previews,
                                              const std::filesystem::path& folder,
                                              const std::optional<std::string>& selected);
    /// Shows new files right away.
    void rescan() { seconds_until_scan_ = 0.0F; }

  private:
    struct Own {
        EffectSource source;
        std::uint64_t version = 0;
    };
    void scan(const std::filesystem::path& folder);
    [[nodiscard]] std::optional<Request> draw_save_dialog();
    [[nodiscard]] std::optional<Request> draw_delete_dialog();

    std::filesystem::path folder_;
    std::vector<Own> own_;
    float seconds_until_scan_ = 0.0F;
    bool open_save_ = false;
    std::string save_name_;
    std::optional<EffectSource> to_delete_;
    bool open_delete_ = false;
};

/// The emitters of an effect side by side, each with its stack of modules.
class EmittersPanel {
  public:
    struct Wish {
        bool restart = false; ///< Something was changed that is best seen from the beginning.
        bool close = false;   ///< The file.
    };
    /// Shows the effect around what is selected. With a `file`, the document is that effect, and
    /// this is its name.
    [[nodiscard]] Wish draw(Document& document, EffectPreviews& previews, ModuleStack& stack,
                            const std::string& file);

  private:
    void draw_add_menu(Document& document, scene::EntityId effect);
    /// Returns what a click wants, to be done after drawing.
    std::function<void()> draw_emitter(Document& document, EffectPreviews& previews,
                                       ModuleStack& stack, scene::EntityId id,
                                       scene::EntityId root);

    scene::EntityId renamed_;
    std::string name_;
};

} // namespace nf::editor
