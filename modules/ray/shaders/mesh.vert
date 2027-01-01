// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

mat4 clip_from_world() { return views[constants.view_index].clip_from_world; }
#include "mesh_vertex.glsl"
