// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core
in vec3 world_pos;

layout (location = 0) out vec4 frag_color;
layout (location = 1) out ivec2 material_global_id;

uniform samplerCube environment_map;

#include "utils/gamma_correction.glsl"

void main()
{

    vec3 env_color = textureLod(environment_map, world_pos, 0.0).rgb;
    frag_color = vec4(env_color, 1.0);
    material_global_id = ivec2(-2, -1);
}
