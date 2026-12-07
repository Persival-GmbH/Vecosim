// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Normal mapping without precomputed tangents.
// The vertex layout carries no TANGENT attribute, so the tangent frame is
// reconstructed per fragment from screen-space derivatives of the world
// position and the UV coordinates.
// Reference: http://www.thetenthplanet.de/archives/1180
vec3 PerturbNormal(vec3 N, vec3 position, vec2 uv)
{
    if (!u_has_normal_texture)
    {
        return N;
    }

    // edge vectors of the pixel triangle
    vec3 dp1 = dFdx(position);
    vec3 dp2 = dFdy(position);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);

    // solve the linear system for the tangent and bitangent
    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;

    float max_length_squared = max(dot(T, T), dot(B, B));
    if (max_length_squared <= 0.0)
    {
        return N;// degenerate UV mapping, keep the geometric normal
    }

    // scale-invariant tangent frame
    float inv_max = inversesqrt(max_length_squared);
    mat3 tbn = mat3(T * inv_max, B * inv_max, N);

    // glTF stores normals in tangent space with the OpenGL (+Y up) convention;
    // u_normal_scale only applies to the X/Y components, see
    // https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#material-normaltexturescale
    vec3 tangent_normal = TEXTURE2D(u_normal_texture, uv).xyz * 2.0 - 1.0;
    tangent_normal.xy *= u_normal_scale;

    return normalize(tbn * tangent_normal);
}
