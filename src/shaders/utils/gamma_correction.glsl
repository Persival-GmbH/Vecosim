// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// We need some simple tone mapping functions
// Basic gamma = 2.2 implementation
// Taken from here:
// https://github.com/KhronosGroup/glTF-Sample-Viewer/blob/master/src/shaders/tonemapping.glsl
const float GAMMA = 2.2;
const float INV_GAMMA = 1.0 / GAMMA;

// linear to sRGB approximation
// see http://chilliant.blogspot.com/2012/08/srgb-approximations-for-hlsl.html
vec3 LINEARtoSRGB(vec3 color) { return pow(color, vec3(INV_GAMMA)); }

// sRGB to linear approximation
// see http://chilliant.blogspot.com/2012/08/srgb-approximations-for-hlsl.html
vec4 SRGBtoLINEAR(vec4 srgb_in)
{
    return vec4(pow(srgb_in.xyz, vec3(GAMMA)), srgb_in.w);
}

vec4 InverseLINEARtoSRGB(vec4 color) // Reverse LINEARtoSRGB, which is applied in final screen pass, effect.
{
    return pow(color, 1.0 / vec4(INV_GAMMA));
}
