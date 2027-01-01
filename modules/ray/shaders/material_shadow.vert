// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

// For the shadows of materials with holes that were made from nodes, which may need everything.
mat4 clip_from_world() {
    return views[constants.view_index].shadow_from_world[constants.cascade];
}
#include "mesh_vertex.glsl"
