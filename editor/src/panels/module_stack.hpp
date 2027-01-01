// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Shows the modules of an emitter one below the other, and the inputs of the chosen one. The
/// overview of a system and the inspector share it, so that both show the same one.
class ModuleStack {
  public:
    /// The modules in their groups, with buttons to add more.
    void draw_rows(Document& document, scene::EntityId emitter);
    /// The inputs of the chosen module. Draws nothing if none of this emitter is chosen.
    /// `draw_picture` shows the choice of a picture, and returns whether it was removed.
    void draw_details(Document& document, scene::EntityId emitter,
                      const std::function<bool(const scene::ParticleModule&)>& draw_picture);
    void choose(scene::EntityId emitter, std::size_t module);

  private:
    struct Place {
        scene::EntityId emitter;
        std::size_t module = 0;
        friend bool operator==(const Place&, const Place&) = default;
    };
    struct Typing { ///< A formula that is not finished, and may have mistakes.
        Place place;
        std::size_t input = 0;
        std::string text;
        std::string problem;
    };
    bool draw_value(scene::ModuleValue& value, const scene::InputInfo& info, std::size_t input);
    bool draw_formula(scene::ModuleValue& value, const scene::InputInfo& info, std::size_t input);
    bool draw_curve(scene::ModuleValue& value, const scene::InputInfo& info);
    bool draw_gradient(scene::ModuleValue& value);
    bool draw_add_menu(scene::ParticlesComponent& particles, scene::ModuleGroup group,
                       std::optional<std::size_t>& added);

    std::optional<Place> chosen_;
    std::optional<Typing> typing_;
    std::string search_;
    /// What is going on in a curve. There can be several, but people work on one.
    struct Curve {
        std::size_t key = 0; ///< The chosen point.
        bool dragging = false;
        float low = 0.0F; ///< What it shows from bottom to top, kept while dragging.
        float high = 1.0F;
    };
    Curve curve_;
    std::size_t curve_of_ = 0; ///< The input that it belongs to.
};

/// Changes whenever the particles look different.
[[nodiscard]] std::uint64_t version_of(const scene::ParticlesComponent& particles);

} // namespace nf::editor
