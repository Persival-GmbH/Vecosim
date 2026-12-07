// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 330 core
layout (location = 0) in vec3 a_pos;

uniform mat4 projection;
uniform mat4 view;

// Direction into the cube map. The scene uses the OSI world frame (x forward, y left, z up), while the environment cube
// maps follow the OpenGL convention with y up (see WorldToCubeMapDirection() in ibl.glsl).
out vec3 world_pos;

void main()
{
    world_pos = vec3(a_pos.x, a_pos.z, -a_pos.y);

    mat4 rot_view = mat4(mat3(view));
    vec4 clip_pos = projection * rot_view * vec4(a_pos, 1.0);

    gl_Position = clip_pos.xyww;
}
