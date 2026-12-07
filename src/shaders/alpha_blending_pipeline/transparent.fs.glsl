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

// shader outputs
layout (location = 1) out float reveal;
layout (location = 0) out vec4 accum;

#include "../utils/gamma_correction.glsl"
#include "../utils/atmosphere.glsl"
#include "utils/pbr.glsl"
#include "utils/shade.glsl"
#include "utils/ibl.glsl"
#include "utils/clearcoat.glsl"
#include "utils/normal_mapping.glsl"

// Atmospheric haze of the environmental effects. The extinction is 0 whenever no haze is shown, in which case
// the transmittance below is 1 and the color passes through unchanged.
uniform float haze_extinction_per_meter;
uniform float haze_scale_height_meters;
uniform vec3 haze_display_color;
uniform bool haze_tone_mapping_enabled;

// The model is mathematically described here
// https://github.com/KhronosGroup/glTF/blob/master/specification/2.0/README.md#appendix-b-brdf-implementation
// We try to use the same or similar names for variables
// One thing that is not described in the documentation is that the BRDF value
// "f" must be multiplied by NdotL at the end.
void main()
{
    vec3 N = normalize(fs_in.Normal);
    if (gl_FrontFacing == false) {
        N = -N;// Flip the normal for back-facing fragments
    }
    vec3 Nc = N;// The clear coat layer uses the geometric normal
    vec2 normal_uv = (normal_texture_transform * vec3((normal_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    N = PerturbNormal(N, fs_in.Position, normal_uv);
    vec3 V = normalize(camera_world_position - fs_in.Position);
    vec3 R = normalize(reflect(-V, N));
    vec3 L = u_light_direction;
    vec3 H = normalize(L + V);

    vec2 base_color_uv = (base_color_texture_transform * vec3((color_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec4 base_color_from_texture = SRGBtoLINEAR(TEXTURE2D(u_base_color_texture, base_color_uv));
    vec2 metallic_roughness_uv = (metallic_roughness_texture_transform * vec3((metallic_roughness_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec4 metallic_roughness_from_texture = TEXTURE2D(u_metallic_roughness_texture, metallic_roughness_uv);
    vec2 emissive_uv = (emissive_texture_transform * vec3((emissive_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec3 emissive = SRGBtoLINEAR(TEXTURE2D(u_emissive_texture, emissive_uv)).rgb * u_emissive_factor;
    vec2 ao_uv = (occlusion_texture_transform * vec3((occlusion_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    float ao = TEXTURE2D(u_occlusion_texture, ao_uv).r;

    vec4 base_color = u_base_color_factor * base_color_from_texture * fs_in.v_color_0;
    float metallic = u_metallic_factor * metallic_roughness_from_texture.b;
    float roughness = u_roughness_factor * metallic_roughness_from_texture.g;

    // https://github.com/KhronosGroup/glTF/blob/master/specification/2.0/README.md#pbrmetallicroughnessmetallicroughnesstexture
    // "The metallic-roughness texture.The metalness values are sampled from the B
    // channel.The roughness values are sampled from the G channel."
    vec2 clearcoat_sample = SampleClearcoat();
    float clearcoat = clearcoat_sample.x;
    float clearcoat_roughness = clearcoat_sample.y;
    vec3 clearcoat_layer = vec3(0.0);
    vec3 color;

    if (lighting_effects_disabled) {
        color = base_color.rgb;
        // Gamma correction compensation
        color = InverseLINEARtoSRGB(vec4(color, 1.0)).xyz;
    } else if (KHR_materials_unlit_is_unlit) {
        // KHR_materials_unlit: the base color is the final color, without any lighting
        color = base_color.rgb;
    } else {
        if (use_ibl && sky_files_are_ready && is_ambient == 0)
        {
            color = getIBLContribution(N, V, roughness, metallic, base_color.rgb, 0.0);
            if (clearcoat > 0.0) {
                clearcoat_layer = ClearcoatIBL(Nc, V, clearcoat_roughness);
            }
        } else {
            vec3 l_0 = L0(N, V, L, H, roughness, metallic, base_color.rgb, is_ambient);
            vec3 ambient = vec3(0.03) * base_color.rgb;
            color = (ambient + l_0) * u_light_intensity;
            if (clearcoat > 0.0 && is_ambient == 0) {
                clearcoat_layer = ClearcoatDirectLight(Nc, V, normalize(L), clearcoat_roughness) * u_light_intensity;
            }
        }
    }

    if (!KHR_materials_unlit_is_unlit) {
        // apply self occlusion
        float occlusion = 1.0 + u_occlusion_strength * (ao - 1.0);
        color = color * occlusion;
        // apply emissive
        color += emissive;
        // the clear coat covers the base layer including its emission
        if (clearcoat > 0.0 && !lighting_effects_disabled) {
            color = ApplyClearcoat(color, clearcoat_layer * occlusion, clearcoat, Nc, V);
        }
    }

    // The screen space haze pass runs before the transparent pass and reads the opaque depth buffer, which transparent
    // surfaces never write to. They therefore have to apply the very same extinction themselves, using the shared helper
    // so the two can never drift apart. Without this, distant windows and light covers stay crisp while the body around
    // them fades into the haze. Only the color is attenuated: the surface stays equally translucent, it is the radiance
    // reaching the camera that is replaced by the haze.
    float haze_transmittance = AtmosphericTransmittance(camera_world_position, fs_in.Position, haze_extinction_per_meter, haze_scale_height_meters);
    color = mix(CompensateToneMapping(haze_display_color, haze_tone_mapping_enabled), color, haze_transmittance);

    vec4 final_color = vec4(color, base_color.a);

    // weight function
    float weight = clamp(pow(min(1.0, final_color.a * 10.0) + 0.01, 3.0) * 1e8 * pow(1.0 - gl_FragCoord.z * 0.9, 3.0), 1e-2, 3e3);// https://jcgt.org/published/0002/02/09/ for reference

    // store pixel color accumulation
    accum = vec4(final_color.rgb * final_color.a, final_color.a) * weight;

    // store pixel revealage threshold
    reveal = final_color.a;
}
