// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core

in vec2 v_quad_uv;
in vec3 v_world_position;

layout (location = 0) out vec4 frag;

#include "utils/atmosphere.glsl"

// Multisampled depth of the opaque scene. The streaks are drawn into the single-sampled resolve framebuffer, whose
// depth attachment is not a copy of the scene depth, so they are depth tested here against the first sample instead
// of by the fixed-function depth test.
uniform sampler2DMS scene_depth;

uniform vec3 camera_world_position;
uniform vec3 streak_display_color;
uniform bool enable_tone_mapping;
uniform float streak_alpha;
uniform float extinction_per_meter;
uniform float scale_height_meters;
uniform float near_fade_meters;
uniform float far_fade_start_meters;
uniform float far_fade_end_meters;

void main() {
    if (gl_FragCoord.z >= texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r) {
        discard;  // behind opaque geometry
    }

    // Soft round cross section instead of a hard edged quad. This also stands in for the
    // anti-aliasing that a single sampled target would not provide.
    float across = 1.0 - abs(v_quad_uv.x);
    float profile = across * across;

    // Comet shaped motion blur: brightest just behind the head, fading out towards the tail.
    float taper = smoothstep(0.0, 0.1, v_quad_uv.y) * (1.0 - smoothstep(0.2, 1.0, v_quad_uv.y));

    float distance_to_camera = distance(camera_world_position, v_world_position);
    // Fade in and out at the boundaries of the particle box so nothing pops when a streak wraps
    // around, and so no drop ever fills the screen right in front of the camera.
    float near_fade = smoothstep(0.0, near_fade_meters, distance_to_camera);
    float far_fade = 1.0 - smoothstep(far_fade_start_meters, far_fade_end_meters, distance_to_camera);

    // The streaks are seen through the same atmosphere as the scene. The weather passes write no
    // depth, so the screen space haze can never reach them: they apply the shared extinction term
    // themselves, which is why both shaders include the very same helper.
    float transmittance = AtmosphericTransmittance(camera_world_position, v_world_position, extinction_per_meter, scale_height_meters);

    float alpha = streak_alpha * profile * taper * near_fade * far_fade * transmittance;
    if (alpha <= 0.002) {
        discard;
    }

    vec3 color = CompensateToneMapping(streak_display_color, enable_tone_mapping);
    frag = vec4(color * alpha, alpha);  // premultiplied
}
