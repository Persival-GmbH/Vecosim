// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

in vec3 v_color;

layout (location = 0) out vec4 frag_color;

void main()
{
    frag_color = vec4(v_color, 1.0);
}
