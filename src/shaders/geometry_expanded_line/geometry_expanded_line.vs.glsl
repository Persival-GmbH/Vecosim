// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

// End points of the line segments in world coordinates; the geometry shader expands each segment.
layout (location = 0) in vec3 in_position;
layout (location = 1) in float in_half_width;
layout (location = 2) in vec4 in_color;

out VS_OUT {
    float half_width;
    vec4 color;
} vs_out;

void main()
{
    vs_out.half_width = in_half_width;
    vs_out.color = in_color;
    gl_Position = vec4(in_position, 1.0);
}
