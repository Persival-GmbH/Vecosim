// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

// Unlit triangles with a color per vertex, in world coordinates (e.g. lane boundaries).
layout (location = 0) in vec3 in_position;
layout (location = 1) in vec3 in_color;

uniform mat4 view_matrix;
uniform mat4 proj_matrix;

out vec3 v_color;

void main()
{
    v_color = in_color;
    gl_Position = proj_matrix * view_matrix * vec4(in_position, 1.0);
}
