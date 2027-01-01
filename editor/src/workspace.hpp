// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ui/icons.hpp"

#include <array>
#include <cstddef>

namespace nf::editor {

/// What somebody is doing. Each has a tab, and its own panels, which stay where the user puts
/// them.
enum class Workspace { Scene, Modeling, Rigging, Materials, Animation, Effects, Game };

struct WorkspaceLook {
    Workspace workspace;
    const char* icon;
    const char* name;
    const char* help;
    /// Added to the name of the layout file.
    const char* file;
};
inline constexpr std::array workspaces{
    WorkspaceLook{Workspace::Scene, icon::scene, "Scene", "Build your world", ""},
    WorkspaceLook{Workspace::Modeling, icon::modeling, "Modeling",
                  "Change points, edges and faces of a shape", "-modeling"},
    WorkspaceLook{Workspace::Rigging, icon::bone, "Rigging",
                  "Give something bones that bend it, and paint their weights", "-rigging"},
    WorkspaceLook{Workspace::Materials, icon::material, "Materials",
                  "Make surfaces out of connected nodes", "-materials"},
    WorkspaceLook{Workspace::Animation, icon::film, "Animation", "Make things move over time",
                  "-animation"},
    WorkspaceLook{Workspace::Effects, icon::quality, "Effects",
                  "Fire, explosions, rain and more with Nex particles", "-effects-2"},
    WorkspaceLook{Workspace::Game, icon::play, "Game", "See and play it without the tools",
                  "-game"},
};

} // namespace nf::editor
