// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 430 core

#if __VERSION__ < 130
#define TEXTURE2D texture2D
#else
#define TEXTURE2D texture
#endif

in VS_OUT {
    vec2 v_tex_coords_0;
    vec2 v_tex_coords_1;
    vec4 v_color_0;
    vec3 world_position;
    vec3 world_normal;
    vec3 Normal;
    vec3 Position;
} fs_in;

#include "utils/regular_pass_uniforms.glsl"
#include "utils/gamma_correction.glsl"

void main()
{
    vec2 base_color_uv = (base_color_texture_transform * vec3((color_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec4 base_color_from_texture = SRGBtoLINEAR(TEXTURE2D(u_base_color_texture, base_color_uv));
    vec4 base_color = u_base_color_factor * base_color_from_texture * fs_in.v_color_0;
    bool is_not_solid_pixel =  (alpha_mode == 2 && base_color.a < alpha_cut_of);
    if (is_not_solid_pixel)
    {
        discard;
    }
}
