// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

// Expands every line segment into a cuboid of +/- half_width around it (also beyond its end points, so consecutive
// segments join without gaps). OpenGL Core profiles do not guarantee line widths above one pixel.
layout (lines) in;
layout (triangle_strip, max_vertices = 36) out;

in VS_OUT {
    float half_width;
    vec4 color;
} gs_in[];

out GS_OUT {
    vec4 color;
} gs_out;

uniform mat4 view_matrix;
uniform mat4 proj_matrix;

vec4 clip_corners[8];

void EmitTriangle(int a, int b, int c)
{
    gl_Position = clip_corners[a]; gs_out.color = gs_in[0].color; EmitVertex();
    gl_Position = clip_corners[b]; gs_out.color = gs_in[0].color; EmitVertex();
    gl_Position = clip_corners[c]; gs_out.color = gs_in[0].color; EmitVertex();
    EndPrimitive();
}

void main()
{
    vec3 front_center = gl_in[0].gl_Position.xyz;
    vec3 back_center = gl_in[1].gl_Position.xyz;
    float thickness = gs_in[0].half_width;
    if (distance(front_center, back_center) < 1e-6) {
        return;
    }

    // The OSI world frame is z up; segments (nearly) along it use the y axis to build the cross section instead.
    vec3 front_direction = normalize(back_center - front_center);
    vec3 world_up = vec3(0.0, 0.0, 1.0);
    if (abs(dot(front_direction, world_up)) > 0.90) {
        world_up = vec3(0.0, 1.0, 0.0);
    }
    vec3 right = normalize(cross(front_direction, world_up));
    vec3 up_direction = normalize(cross(right, front_direction));

    vec3 front = front_center - thickness * front_direction;
    vec3 back = back_center + thickness * front_direction;
    vec3 up = thickness * up_direction;
    vec3 side = thickness * right;
    vec3 corners[8];
    corners[0] = front - up - side;  // front, bottom, left
    corners[1] = front - up + side;  // front, bottom, right
    corners[2] = front + up - side;  // front, top, left
    corners[3] = front + up + side;  // front, top, right
    corners[4] = back - up + side;   // back, bottom, right
    corners[5] = back - up - side;   // back, bottom, left
    corners[6] = back + up - side;   // back, top, left
    corners[7] = back + up + side;   // back, top, right

    mat4 clip_from_world = proj_matrix * view_matrix;
    for (int i = 0; i < 8; ++i) {
        clip_corners[i] = clip_from_world * vec4(corners[i], 1.0);
    }

    EmitTriangle(0, 1, 2);  // front
    EmitTriangle(1, 2, 3);
    EmitTriangle(4, 5, 6);  // back
    EmitTriangle(4, 6, 7);
    EmitTriangle(0, 2, 5);  // left
    EmitTriangle(2, 5, 6);
    EmitTriangle(1, 3, 4);  // right
    EmitTriangle(3, 4, 7);
    EmitTriangle(2, 3, 6);  // top
    EmitTriangle(3, 6, 7);
    EmitTriangle(0, 1, 5);  // bottom
    EmitTriangle(1, 4, 5);
}
