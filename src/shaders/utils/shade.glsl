// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "pbr.glsl"

vec3 L0(vec3 N, vec3 V, vec3 L, vec3 H, float roughness, float metallic, vec3 base_color, int is_ambient)
{

    if (is_ambient == 1) {
        float ambient_strength = 0.1;
        return base_color * ambient_strength;
    }

    float ior = khr_material_ior;
    vec3 f0_dielectric = vec3(pow((ior - 1.0) /  (ior + 1.0), 2.0));
    vec3 F0 = mix(f0_dielectric, base_color, metallic);

    vec4 specular_texture = vec4(1.0);
    vec2 specular_texture_uv = (specular_texture_transform * vec3((specular_coord_set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;
    vec2 specular_color_texture_uv = (specular_color_texture_transform * vec3((specular_color_coord_Set > 0 ? fs_in.v_tex_coords_1 : fs_in.v_tex_coords_0).xy, 1)).xy;

    specular_texture.a = TEXTURE2D(specular_sampler, specular_texture_uv).a * KHR_materials_specular_specular_factor;
    specular_texture.rgb = SRGBtoLINEAR(TEXTURE2D(specular_color_sampler, specular_color_texture_uv)).rgb * KHR_materials_specular_specular_color_factor;

    F0 *= specular_texture.rgb * specular_texture.a;

    // cook-torrance brdf
    float NDF = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 kS = F;
    vec3 kD = vec3(1.0) - kS;
    kD *= 1.0 - metallic;

    vec3 numerator = NDF * G * F;
    float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001;
    vec3 specular = numerator / denominator;

    // add to outgoing radiance Lo
    float NdotL = max(dot(N, L), 0.0);
    return (kD * base_color / M_PI + specular) * NdotL;
}
