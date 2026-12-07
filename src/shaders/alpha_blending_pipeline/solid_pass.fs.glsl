// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 430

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

layout (location = 0) out vec4 f_color;
layout (location = 1) out ivec2 material_global_id;

#include "utils/gamma_correction.glsl"
#include "utils/pbr.glsl"
#include "utils/shade.glsl"
#include "utils/hash.glsl"
#include "utils/ibl.glsl"
#include "utils/clearcoat.glsl"
#include "utils/road_wetness.glsl"
#include "utils/shadows.glsl"
#include "utils/normal_mapping.glsl"

bool FalseColorRenderEnabled()
{
    return color_by_material_id == 1 || color_by_geometry_id == 1 || color_by_primitive_id == 1 || color_by_open_material_existence == 1 || color_by_open_material_id == 1;
}

mat4 RemoveWorldTransformation(mat4 matrix)
{
    return inverse(original_model_matrix) * matrix;
}

vec2 GetMissingOpenMaterialTextureCoordinates()
{
    if (!FalseColorRenderEnabled()) return vec2(0, 0);
    mat4 new_model = RemoveWorldTransformation(model_matrix);
    vec3 world_normal = normalize(vec3(transpose(inverse(new_model)) * vec4(fs_in.world_normal, 0)));

    float world_normal_x = abs(world_normal.x);
    float world_normal_y = abs(world_normal.y);
    float world_normal_z = abs(world_normal.z);

    if (world_normal_x > world_normal_y && world_normal_x > world_normal_z)
    {
        return vec3(camera_positive_x * new_model * vec4(fs_in.world_position, 1)).xy;
    }
    else if (world_normal_y > world_normal_x && world_normal_y > world_normal_z)
    {
        return vec3(camera_positive_y * new_model * vec4(fs_in.world_position, 1)).xy;
    }
    else if (world_normal_z > world_normal_y && world_normal_z > world_normal_x)
    {
        return vec3(camera_positive_z * new_model * vec4(fs_in.world_position, 1)).xy;
    }
    else
    {
        return vec2(1, 0);
    }
}

// The model is mathematically described here
// https://github.com/KhronosGroup/glTF/blob/master/specification/2.0/README.md#appendix-b-brdf-implementation
// We try to use the same or similar names for variables
// One thing that is not described in the documentation is that the BRDF value
// "f" must be multiplied by NdotL at the end.
void main()
{
    vec2 tex_coords = GetMissingOpenMaterialTextureCoordinates();
    vec3 N = normalize(fs_in.Normal);
    if (gl_FrontFacing == false) {
        N = -N;// Flip the normal for back-facing fragments
    }
    vec3 Nc = N;// The clear coat layer uses the geometric normal
    vec2 normal_uv = (normal_texture_transform * vec3((normal_texture_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    N = PerturbNormal(N, fs_in.Position, normal_uv);
    vec3 V = normalize(camera_world_position - fs_in.Position);
    vec3 R = normalize(reflect(-V, N));
    vec3 L = normalize(u_light_direction);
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
    bool is_not_solid_pixel = !FalseColorRenderEnabled() && ((alpha_mode == 2 && base_color.a < alpha_cut_of));
    if (is_not_solid_pixel)
    {
        discard;
    }
    // https://github.com/KhronosGroup/glTF/blob/master/specification/2.0/README.md#pbrmetallicroughnessmetallicroughnesstexture
    // "The metallic-roughness texture.The metalness values are sampled from the B
    // channel.The roughness values are sampled from the G channel."
    float metallic = clamp(u_metallic_factor * metallic_roughness_from_texture.b, 0.0, 1.0);
    float roughness = clamp(u_roughness_factor * metallic_roughness_from_texture.g, 0.0, 1.0);
    vec2 clearcoat_sample = SampleClearcoat();
    float clearcoat = clearcoat_sample.x;
    float clearcoat_roughness = clearcoat_sample.y;

    // A wet road (after Lekner and Dorf 1988): the water in the pores darkens the
    // surface (by half under a film, by up to 70 % under a puddle, which fills the pores completely), the water fills its texture (the film flattens the normal map by 70 %, a puddle fully), and the water is
    // a smooth layer on top, layered like a clear coat: glossy as a film, a mirror as a puddle or standing water.
    if (!FalseColorRenderEnabled() && !lighting_effects_disabled && !KHR_materials_unlit_is_unlit) {
        RoadWater water = RoadWaterAt(fs_in.Position, Nc);
        float water_cover = max(water.film, water.puddle);
        if (water_cover > 0.0) {
            base_color.rgb *= 1.0 - min(0.5 * water.film + 0.25 * water.puddle, 0.7);
            N = normalize(mix(N, Nc, max(0.7 * water.film, water.puddle)));
            H = normalize(L + V);
            float water_roughness = mix(0.15, 0.03, water.puddle);
            clearcoat_roughness = water_cover >= clearcoat ? water_roughness : min(clearcoat_roughness, water_roughness);
            clearcoat = max(clearcoat, water_cover);
        }
    }
    float shadow = shadow_is_enabled && is_ambient == 0 ? SampleShadowPCF(vec4(fs_in.Position, 1.0), N, L) : 0;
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
            vec3 l_0 = L0(N, V, L, H, roughness, metallic, base_color.rgb, is_ambient) * (1.0 - shadow);
            vec3 ambient = vec3(0.03) * base_color.rgb;
            vec3 direct_light = (ambient + l_0);
            vec3 ibl_light = getIBLContribution(N, V, roughness, metallic, base_color.rgb, shadow);
            color = (direct_light * 8 * vec3(1.0, 0.6, 0.3) + ibl_light);
            if (clearcoat > 0.0) {
                vec3 clearcoat_direct = ClearcoatDirectLight(Nc, V, L, clearcoat_roughness) * (1.0 - shadow);
                clearcoat_layer = clearcoat_direct * 8 * vec3(1.0, 0.6, 0.3) + ClearcoatIBL(Nc, V, clearcoat_roughness);
            }
        } else {
            vec3 l_0 = L0(N, V, L, H, roughness, metallic, base_color.rgb, is_ambient) * (1.0 - shadow);
            vec3 ambient = vec3(0.03) * base_color.rgb;
            color = (ambient + l_0) * u_light_intensity;
            if (clearcoat > 0.0 && is_ambient == 0) {
                clearcoat_layer = ClearcoatDirectLight(Nc, V, L, clearcoat_roughness) * (1.0 - shadow) * u_light_intensity;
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

    // handle false coloring if enabled
    vec4 color_by_open_material_existence_color = vec4(texture(u_missing_open_material_extension_texture, tex_coords).xyz, 1) * float(is_open_material_exist == 0)
    + vec4(0, 1, 0, 1) * float(is_open_material_exist == 1)
    + vec4(texture(u_missing_open_material_extension_file_texture, tex_coords).xyz, 1) * float(is_open_material_exist == 2);// 0 not found / 1 exist / 2 exist but the link is not valid

    bool is_red = open_material_id_color == vec3(1, 0, 0);
    bool is_green = open_material_id_color == vec3(0, 1, 0);
    vec4 color_by_open_material_id_color = vec4(texture(u_missing_open_material_extension_texture, tex_coords).xyz, 1) * float(is_red)
    + vec4(texture(u_missing_open_material_extension_file_texture, tex_coords).xyz, 1) * float(is_green)
    + (vec4(texture(u_missing_open_material_extension_file_texture, tex_coords).xyz, 1) * float(is_open_material_exist == 2) + vec4(open_material_id_color, 1) * float(is_open_material_exist != 2)) * float(!is_red && !is_green);

    vec4 false_rendering_color = float(color_by_primitive_id) * vec4(hashedColor(int(gl_PrimitiveID)), 1)
    + float(color_by_geometry_id) * vec4(hashedColor(int(geometry_id)), 1)
    + float(color_by_material_id) * vec4(hashedColor(int(material_id)), 1)
    + float(color_by_open_material_existence) * color_by_open_material_existence_color
    + float(color_by_open_material_id) * color_by_open_material_id_color;

    f_color = mix(vec4(color, 1), false_rendering_color, float(FalseColorRenderEnabled()));
    gl_FragDepth = mix(0.0, 0.001, gl_FragCoord.z) * use_depth_offset + gl_FragCoord.z * (1 - use_depth_offset);
    material_global_id = open_material_global_id;
}
