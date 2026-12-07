// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// KHR_materials_clearcoat
// https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_clearcoat/README.md
// The clear coat is a thin dielectric layer (IOR 1.5, so F0 = 0.04) on top of the base material, as found on car paint.
// It is layered with the Fresnel weighted mix from the extension specification:
//   color = base * (1 - clearcoat * F_c(V, N_c)) + clearcoat * clearcoat_brdf
// clearcoatNormalTexture is not supported, the clear coat layer is shaded with the geometric normal.
// Requires pbr.glsl and ibl.glsl to be included before this file.

const vec3 kClearcoatF0 = vec3(0.04);

// Returns (clear coat intensity, clear coat roughness) of the current fragment.
vec2 SampleClearcoat()
{
    if (KHR_materials_clearcoat_clearcoat_factor <= 0.0)
    {
        return vec2(0.0);
    }
    vec2 clearcoat_uv = (clearcoat_texture_transform * vec3((clearcoat_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec2 clearcoat_roughness_uv = (clearcoat_roughness_texture_transform * vec3((clearcoat_roughness_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;

    // The intensity is stored in the R channel and the roughness in the G channel, both in linear space.
    float clearcoat = KHR_materials_clearcoat_clearcoat_factor * TEXTURE2D(clearcoat_sampler, clearcoat_uv).r;
    float clearcoat_roughness = KHR_materials_clearcoat_clearcoat_roughness_factor * TEXTURE2D(clearcoat_roughness_sampler, clearcoat_roughness_uv).g;
    return clamp(vec2(clearcoat, clearcoat_roughness), 0.0, 1.0);
}

// Specular response of the clear coat layer to the directional light, already multiplied by NdotL.
vec3 ClearcoatDirectLight(vec3 Nc, vec3 V, vec3 L, float clearcoat_roughness)
{
    vec3 H = normalize(L + V);
    return SpectralReflection(Nc, V, L, H, kClearcoatF0, clearcoat_roughness) * clampedDot(Nc, L);
}

// Specular response of the clear coat layer to the image based lighting.
vec3 ClearcoatIBL(vec3 Nc, vec3 V, float clearcoat_roughness)
{
    return getIBLRadianceGGX(Nc, V, clearcoat_roughness) * getIBLGGXFresnel(Nc, V, clearcoat_roughness, kClearcoatF0, 1.0);
}

// Layers the clear coat on top of the already shaded base material.
vec3 ApplyClearcoat(vec3 base_layer, vec3 clearcoat_layer, float clearcoat, vec3 Nc, vec3 V)
{
    vec3 clearcoat_fresnel = fresnelSchlick(clampedDot(Nc, V), kClearcoatF0);
    return base_layer * (1.0 - clearcoat * clearcoat_fresnel) + clearcoat * clearcoat_layer;
}
