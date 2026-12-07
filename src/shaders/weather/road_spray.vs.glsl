// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 430 core

// One soft puff of road spray per instance, as a quad that faces the camera. The particles are computed on the CPU
// (weather/road_spray.h) and stored as two vec4 each: (position, radius) and (opacity, seed, 0, 0).

layout (std430, binding = 2) readonly buffer SprayParticles {
    vec4 particles[];
};

uniform mat4 view_matrix;
uniform mat4 proj_matrix;

out vec2 v_quad_uv;  // [-1, 1] across the puff
out vec3 v_world_position;
out float v_radius;
out float v_opacity;
out float v_seed;

void main() {
    vec4 center_radius = particles[2 * gl_InstanceID];
    vec4 opacity_seed = particles[2 * gl_InstanceID + 1];

    // The camera's right and up axes in the world are the first two rows of the view rotation.
    vec3 right = vec3(view_matrix[0][0], view_matrix[1][0], view_matrix[2][0]);
    vec3 up = vec3(view_matrix[0][1], view_matrix[1][1], view_matrix[2][1]);
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;  // (-1,-1), (1,-1), (-1,1), (1,1)

    v_world_position = center_radius.xyz + (right * corner.x + up * corner.y) * center_radius.w;
    v_quad_uv = corner;
    v_radius = center_radius.w;
    v_opacity = opacity_seed.x;
    v_seed = opacity_seed.y;
    gl_Position = proj_matrix * view_matrix * vec4(v_world_position, 1.0);
}
