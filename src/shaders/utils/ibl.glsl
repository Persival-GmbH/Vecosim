// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

float clampedDot(vec3 x, vec3 y)
{
    return clamp(dot(x, y), 0.0, 1.0);
}

// The scene is shaded in the OSI world frame (x forward, y left, z up), while the environment cube maps follow the
// OpenGL convention with y up. World directions are therefore mapped onto the cube map axes before sampling.
vec3 WorldToCubeMapDirection(vec3 world_direction)
{
    return vec3(world_direction.x, world_direction.z, -world_direction.y);
}

vec3 getDiffuseLight(vec3 n)
{
    return texture(irradiance_map, WorldToCubeMapDirection(n)).rgb;
}

vec4 getSpecularSample(vec3 reflection, float lod)
{
    return textureLod(prefilter_map, WorldToCubeMapDirection(reflection), lod);
}

vec3 getIBLRadianceGGX(vec3 n, vec3 v, float roughness)
{
    float lod = roughness * float(textureQueryLevels(prefilter_map) - 1);
    vec3 reflection = normalize(reflect(-v, n));
    vec4 specularSample = getSpecularSample(reflection, lod);
    return specularSample.rgb;
}

vec3 getIBLGGXFresnel(vec3 n, vec3 v, float roughness, vec3 F0, float specularWeight)
{
    // see https://bruop.github.io/ibl/#single_scattering_results at Single Scattering Results
    // Roughness dependent fresnel, from Fdez-Aguera
    float NdotV = clampedDot(n, v);
    vec2 brdfSamplePoint = clamp(vec2(NdotV, roughness), vec2(0.0, 0.0), vec2(1.0, 1.0));
    vec2 f_ab = texture(brdf_lut_texture, brdfSamplePoint).rg;
    vec3 Fr = max(vec3(1.0 - roughness), F0) - F0;
    vec3 k_S = F0 + Fr * pow(1.0 - NdotV, 5.0);
    vec3 FssEss = specularWeight * (k_S * f_ab.x + f_ab.y);

    // Multiple scattering, from Fdez-Aguera
    float Ems = (1.0 - (f_ab.x + f_ab.y));
    vec3 F_avg = specularWeight * (F0 + (1.0 - F0) / 21.0);
    vec3 FmsEms = Ems * FssEss * F_avg / (1.0 - F_avg * Ems);

    return FssEss + FmsEms;
}

vec3 getIBLContribution(vec3 n, vec3 v, float roughness, float metallic, vec3 base_color, float shadow)
{
    vec3 f_specular_dielectric = vec3(0.0);
    vec3 f_specular_metal = vec3(0.0);
    vec3 f_diffuse = vec3(0.0);
    vec3 f_dielectric_brdf_ibl = vec3(0.0);
    vec3 f_metal_brdf_ibl = vec3(0.0);

    f_diffuse = getDiffuseLight(n) * base_color;
    f_specular_metal = getIBLRadianceGGX(n, v, roughness);
    f_specular_dielectric = f_specular_metal;

    vec3 f_metal_fresnel_ibl = getIBLGGXFresnel(n, v, roughness, base_color, 1.0);
    f_metal_brdf_ibl = f_metal_fresnel_ibl * f_specular_metal;

    float ior = khr_material_ior;
    vec3 f0_dielectric = vec3(pow((ior - 1.0) /  (ior + 1.0), 2.0));
    vec4 specular_texture = vec4(1.0);

    vec2 specular_texture_uv = (specular_texture_transform * vec3((specular_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec2 specular_color_texture_uv = (specular_color_texture_transform * vec3((specular_color_coord_Set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;

    specular_texture.a = TEXTURE2D(specular_sampler, specular_texture_uv).a;
    specular_texture.rgb = SRGBtoLINEAR(TEXTURE2D(specular_color_sampler, specular_color_texture_uv)).rgb;

    f0_dielectric = min(f0_dielectric * KHR_materials_specular_specular_color_factor * specular_texture.rgb, vec3(1.0));
    float specular_weight = KHR_materials_specular_specular_factor * specular_texture.a;

    vec3 f_dielectric_fresnel_ibl = getIBLGGXFresnel(n, v, roughness, f0_dielectric, specular_weight);

    f_dielectric_brdf_ibl = mix(f_diffuse, f_specular_dielectric, f_dielectric_fresnel_ibl);

    vec3 color = mix(f_dielectric_brdf_ibl, f_metal_brdf_ibl, metallic);

    return color;
}
