// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

// Sensor points as point sprites: positions in the sensor frame, one value per point.
layout (location = 0) in vec3 in_position;
layout (location = 1) in float in_value;

uniform mat4 model_matrix;  // sensor frame to world
uniform mat4 view_matrix;
uniform mat4 proj_matrix;
uniform float point_size;   // device pixels

flat out float v_value;
flat out vec3 v_world_position;

void main()
{
    vec4 world_position = model_matrix * vec4(in_position, 1.0);
    v_value = in_value;
    v_world_position = world_position.xyz;
    gl_Position = proj_matrix * view_matrix * world_position;
    gl_PointSize = point_size;
}
