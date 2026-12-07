// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core

// shader inputs
in vec2 texture_coords;

// shader outputs
layout (location = 0) out vec4 frag;

#include "../utils/gamma_correction.glsl"

// screen image
uniform sampler2D screen;
uniform isampler2D material_id_texture;
uniform bool enable_tone_mapping;
uniform int selected_material_id;

vec3 HandleMaterialSelectionIfEnabled(int selected_mat, vec3 input_color){
    if (selected_mat < 0) {
        return input_color;
    }

    // texelFetch uses integer pixel coordinates and bypasses sampler state entirely.
    int current_pixel_material_id = texelFetch(material_id_texture, ivec2(gl_FragCoord.xy), 0).r;
    if (current_pixel_material_id < -1) {
        return input_color;
    }

    if (current_pixel_material_id == selected_mat && current_pixel_material_id >= 0) {
        return vec3(1.0, 0.0, 0.0);
    }

    if (current_pixel_material_id != selected_mat && selected_mat >= 0) {
        // gray out
        float gray = dot(input_color, vec3(0.2126, 0.7152, 0.0722));
        return mix(input_color, vec3(gray), 0.5);
    }

    return input_color;
}

void main()
{
    // The screen texture may be larger than the target (render targets are allocated in steps); the frame occupies its
    // lower left corner, which maps 1:1 onto the target pixels.
    vec3 color  = texelFetch(screen, ivec2(gl_FragCoord.xy), 0).rgb;
    color = HandleMaterialSelectionIfEnabled(selected_material_id, color);
    if (enable_tone_mapping)
    {
        color = color / (color + vec3(1.0));
    }
    color = pow(color, vec3(1.0/2.2));
    frag = vec4(color, 1.0);
}

