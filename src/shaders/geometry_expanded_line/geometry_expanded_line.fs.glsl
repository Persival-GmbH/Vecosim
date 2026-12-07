// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

in GS_OUT {
    vec4 color;
} fs_in;

layout (location = 0) out vec4 frag_color;

void main()
{
    frag_color = fs_in.color;
}
