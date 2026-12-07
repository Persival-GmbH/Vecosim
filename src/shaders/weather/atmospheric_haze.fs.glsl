// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 420 core

in vec2 texture_coords;

layout (location = 0) out vec4 frag;

#include "utils/atmosphere.glsl"

// Multisampled depth of the opaque scene; its first sample is used. The haze is drawn into the single-sampled resolve
// framebuffer, whose own depth attachment is not a copy of the scene depth.
uniform sampler2DMS scene_depth;

// Distance at which the background (sky or clear color) is assumed. The far plane of the view follows the camera
// distance, so the background is placed at this fixed distance instead to keep its haze independent of the zoom.
uniform float background_distance_meters;

uniform mat4 inverse_view_projection;
uniform vec3 camera_world_position;
uniform vec3 haze_display_color;
uniform bool enable_tone_mapping;
uniform float extinction_per_meter;
uniform float scale_height_meters;

void main() {
    float depth = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;

    // Unproject to the world position of the surface seen through this pixel. Background pixels
    // carry depth 1.0, either from the sky box or from the depth clear; they are placed at the fixed
    // background distance along their view ray, where the height falloff of the model washes out the
    // horizon while leaving the zenith comparatively clear.
    vec4 clip_position = vec4(texture_coords * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 world_position = inverse_view_projection * clip_position;
    vec3 surface_position = world_position.xyz / world_position.w;
    if (depth >= 1.0) {
        surface_position = camera_world_position + normalize(surface_position - camera_world_position) * background_distance_meters;
    }

    float haze = 1.0 - AtmosphericTransmittance(camera_world_position, surface_position, extinction_per_meter, scale_height_meters);
    if (haze <= 0.002) {
        discard;
    }

    // Premultiplied alpha, so blending with (GL_ONE, GL_ONE_MINUS_SRC_ALPHA) yields
    // mix(scene_color, haze_color, haze).
    vec3 color = CompensateToneMapping(haze_display_color, enable_tone_mapping);
    frag = vec4(color * haze, haze);
}
