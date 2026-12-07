// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core

#include "utils/hash.glsl"

uniform mat4 view_matrix;
uniform mat4 proj_matrix;
uniform vec3 camera_world_position;

uniform vec3 box_half_extent;  // half extent of the particle box, which is centered on the camera
uniform vec3 drift;            // fall_velocity * animation time, already wrapped into one box period
uniform vec3 fall_velocity;    // m/s in the OSI world frame

uniform float streak_length;    // meters
uniform float streak_width;     // meters
uniform float min_pixel_width;  // minimum on-screen streak width in pixels
uniform float tan_half_fov;
uniform float viewport_height;

out vec2 v_quad_uv;  // x in [-1, 1] across the streak, y in [0, 1] from head to tail
out vec3 v_world_position;

void main() {
    float id = float(gl_InstanceID);
    // hash.glsl only offers a scalar hash, so draw three decorrelated values the way hashedColor()
    // does. The result is a fixed, evenly distributed cell position per instance.
    vec3 seed = vec3(hash(id + 0.5), hash(id * 2.3 + 11.0), hash(id * 5.7 + 71.0));
    vec3 span = 2.0 * box_half_extent;

    // Advect the field, then wrap it into a box that follows the camera. Because every step is a
    // mod(), the rain field is infinite, seamless and stateless: the same animation time always
    // produces the same image. GLSL mod() is floor based, so negative arguments work as well.
    vec3 offset = seed * span + drift - camera_world_position;
    offset = mod(offset + box_half_extent, span) - box_half_extent;
    vec3 head = camera_world_position + offset;

    // Motion blur elongation: the streak lies along the velocity vector.
    vec3 axis = normalize(fall_velocity) * streak_length;
    vec3 tail = head - axis;

    // Billboard the streak by expanding perpendicular to both the streak and the view ray.
    vec3 side_direction = cross(axis, camera_world_position - head);
    float side_length = length(side_direction);
    vec3 side = side_length > 1e-6 ? side_direction / side_length : vec3(1.0, 0.0, 0.0);

    float along = float(gl_VertexID >> 1);             // 0, 0, 1, 1
    float across = float(gl_VertexID & 1) * 2.0 - 1.0; // -1, +1, -1, +1
    vec3 center = mix(head, tail, along);

    // A raindrop is sub-pixel at any useful distance, so enforce a minimum screen space width.
    float view_depth = max(-(view_matrix * vec4(center, 1.0)).z, 1e-3);
    float meters_per_pixel = 2.0 * view_depth * tan_half_fov / viewport_height;
    float half_width = 0.5 * max(streak_width, min_pixel_width * meters_per_pixel);

    v_world_position = center + side * across * half_width;
    v_quad_uv = vec2(across, along);
    gl_Position = proj_matrix * view_matrix * vec4(v_world_position, 1.0);
}
