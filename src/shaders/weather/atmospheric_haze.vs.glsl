// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core

out vec2 texture_coords;

// Full screen triangle generated purely from the vertex id: no vertex buffer, no attributes.
// gl_VertexID 0 -> (0, 0), 1 -> (2, 0), 2 -> (0, 2) in texture coordinates.
void main() {
    texture_coords = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(texture_coords * 2.0 - 1.0, 0.0, 1.0);
}
