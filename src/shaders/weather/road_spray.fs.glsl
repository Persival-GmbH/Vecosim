// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 430 core

in vec2 v_quad_uv;
in vec3 v_world_position;
in float v_radius;
in float v_opacity;
in float v_seed;

layout (location = 0) out vec4 frag;

#include "utils/atmosphere.glsl"

// Multisampled depth of the opaque scene; the spray is drawn into the single-sampled resolve framebuffer without the
// fixed-function depth test (see rain_streak.fs.glsl).
uniform sampler2DMS scene_depth;

uniform vec3 camera_world_position;
uniform vec3 spray_display_color;
uniform bool enable_tone_mapping;
uniform float extinction_per_meter;
uniform float scale_height_meters;
uniform vec2 depth_from_ndc;  // (P[2][2], P[3][2]) of the projection: view distance = P[3][2] / (z_ndc + P[2][2])

// Value noise of a position, for the ragged shape of a puff.
float SprayHash(vec2 cell) {
    return fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453);
}

float SprayNoise(vec2 position) {
    vec2 cell = floor(position);
    vec2 fraction = position - cell;
    vec2 fade = fraction * fraction * (3.0 - 2.0 * fraction);
    float bottom = mix(SprayHash(cell), SprayHash(cell + vec2(1.0, 0.0)), fade.x);
    float top = mix(SprayHash(cell + vec2(0.0, 1.0)), SprayHash(cell + vec2(1.0, 1.0)), fade.x);
    return mix(bottom, top, fade.y);
}

float ViewDistance(float depth) {
    return depth_from_ndc.y / ((2.0 * depth - 1.0) + depth_from_ndc.x);
}

void main() {
    // A soft puff, dense in the middle and fading to nothing at its rim, with a ragged, cloudy texture: two octaves of
    // noise, shifted and turned by the seed of the particle, so that no two puffs look alike.
    float radial = dot(v_quad_uv, v_quad_uv);
    if (radial >= 1.0) {
        discard;
    }
    float angle = 6.2831853 * v_seed;
    vec2 turned = mat2(cos(angle), sin(angle), -sin(angle), cos(angle)) * v_quad_uv;
    vec2 offset = vec2(v_seed * 91.7, v_seed * 37.3);
    float cloud = 0.65 * SprayNoise(turned * 2.5 + offset) + 0.35 * SprayNoise(turned * 6.0 + offset.yx);
    float profile = (1.0 - radial) * (1.0 - radial) * smoothstep(0.15, 0.75, cloud + 0.3 * (1.0 - radial));

    float scene = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
    if (gl_FragCoord.z >= scene) {
        discard;  // behind opaque geometry
    }
    // Soft particle: the puff fades out where it meets the road or a vehicle instead of being cut off by it. Infinite
    // distances (the sky, depth 1) leave it unchanged.
    float gap = ViewDistance(scene) - ViewDistance(gl_FragCoord.z);
    float contact = scene >= 1.0 ? 1.0 : clamp(gap / max(v_radius, 0.01), 0.0, 1.0);

    // The spray is seen through the same atmosphere as the scene, like the rain.
    float transmittance = AtmosphericTransmittance(camera_world_position, v_world_position, extinction_per_meter, scale_height_meters);

    float alpha = v_opacity * profile * contact * transmittance;
    if (alpha <= 0.002) {
        discard;
    }
    vec3 color = CompensateToneMapping(spray_display_color, enable_tone_mapping);
    frag = vec4(color * alpha, alpha);  // premultiplied
}
