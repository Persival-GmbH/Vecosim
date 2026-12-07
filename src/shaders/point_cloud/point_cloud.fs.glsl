// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450 core

#include "../utils/atmosphere.glsl"
#include "../utils/gamma_correction.glsl"

flat in float v_value;
flat in vec3 v_world_position;

layout (location = 0) out vec4 frag_color;

// render::PointColoring: 0 colormap, 1 distinct colors, 2 solid color.
uniform int coloring;
// render::PointSprite: 0 circle, 1 ring, 2 rose, 3 square, 4 star.
uniform int shape;
uniform sampler2D colormap;
// Colormap position of a value: value * colormap_scale + colormap_offset, 0 for the minimum and 1 for the maximum.
uniform float colormap_scale;
uniform float colormap_offset;
// scene::SceneStyle::kDistinctColors; the size must match kDistinctColorCount.
uniform vec3 distinct_colors[40];
uniform vec3 solid_color;
// The final screen pass tone maps the scene.
uniform bool tone_mapping_enabled;

// Atmospheric haze of the environmental effects, as for transparent surfaces.
uniform vec3 camera_world_position;
uniform float haze_extinction_per_meter;
uniform float haze_scale_height_meters;
uniform vec3 haze_display_color;
uniform bool haze_tone_mapping_enabled;

// Whether a fragment of the point sprite belongs to the shape; p runs from -1 to 1 across the sprite.
bool InsideShape(vec2 p)
{
    float squared_radius = dot(p, p);
    switch (shape) {
        case 0:  // circle
            return squared_radius <= 1.0;
        case 1: {  // ring
            float radius = sqrt(squared_radius);
            return squared_radius <= radius && squared_radius >= radius * 0.75;
        }
        case 2:  // rose
            return squared_radius <= cos(atan(p.y, p.x) * 5.0);
        case 3:  // square
            return true;
        case 4:  // star
            return squared_radius <= 0.5 * exp(cos(atan(p.y, p.x) * 5.0) * 0.75);
        default:
            return false;
    }
}

vec3 DisplayColor()
{
    if (coloring == 2) {
        return solid_color;
    }
    if (coloring == 1) {
        return distinct_colors[clamp(int(v_value), 0, distinct_colors.length() - 1)];
    }
    // The colormap runs from violet to red; the minimum of the range is drawn red.
    float position = clamp(v_value * colormap_scale + colormap_offset, 0.0, 1.0);
    return texture(colormap, vec2(1.0 - position, 0.5)).rgb;
}

void main()
{
    if (!InsideShape(gl_PointCoord * 2.0 - vec2(1.0))) {
        discard;
    }
    // The colors are display colors: undo the gamma correction and tone mapping of the final screen pass, so that they
    // appear unchanged on screen, whether the points are depth-tested or drawn on top.
    vec3 linear_color = InverseLINEARtoSRGB(vec4(clamp(DisplayColor(), 0.0, 0.999), 1.0)).rgb;
    vec3 color = CompensateToneMapping(linear_color, tone_mapping_enabled);
    float haze_transmittance = AtmosphericTransmittance(camera_world_position, v_world_position, haze_extinction_per_meter, haze_scale_height_meters);
    color = mix(CompensateToneMapping(haze_display_color, haze_tone_mapping_enabled), color, haze_transmittance);
    frag_color = vec4(color, 1.0);
}
