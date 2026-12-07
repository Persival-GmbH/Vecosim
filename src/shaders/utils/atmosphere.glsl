// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Shared atmospheric extinction model of the weather visualization.
//
// Both the full screen haze pass and the rain streaks use these functions with the same uniforms,
// so the scene and the rain always recede into the distance at exactly the same rate.

// Analytic optical depth along a segment through an atmosphere whose density falls off
// exponentially with height:
//
//   tau = integral over the segment of sigma_0 * exp(-h(s) / H) ds
//       = sigma_0 * L * exp(-h0 / H) * (1 - exp(-dh / H)) / (dh / H)
//
// Both endpoints are in the OSI world frame, where z is up. The height falloff is what keeps the
// zenith of the sky clear while the horizon washes out, which a homogeneous fog cannot do.
float AtmosphericOpticalDepth(vec3 from_position, vec3 to_position, float sigma_0, float scale_height) {
    if (sigma_0 <= 0.0 || scale_height <= 0.0) {
        return 0.0;
    }
    vec3 segment = to_position - from_position;
    float segment_length = length(segment);
    if (segment_length <= 0.0) {
        return 0.0;
    }
    float density_at_start = exp(-from_position.z / scale_height);
    float height_delta = segment.z / scale_height;
    // (1 - exp(-x)) / x, expanded around 0 so a horizontal ray stays finite.
    float falloff = abs(height_delta) < 1e-4 ? 1.0 - 0.5 * height_delta
                                             : (1.0 - exp(-height_delta)) / height_delta;
    // The clamp keeps exp(-tau) from underflowing to a denormal below the camera, where the
    // exponential density term grows above one.
    return clamp(sigma_0 * segment_length * density_at_start * falloff, 0.0, 40.0);
}

// Fraction of the radiance leaving `to_position` that reaches `from_position`.
float AtmosphericTransmittance(vec3 from_position, vec3 to_position, float sigma_0, float scale_height) {
    return exp(-AtmosphericOpticalDepth(from_position, to_position, sigma_0, scale_height));
}

// The scene texture holds linear HDR radiance that the final screen pass tone maps with c / (c + 1).
// A color that has to read as `display_color` on screen must therefore be pre-multiplied by the
// inverse of that curve.
vec3 CompensateToneMapping(vec3 display_color, bool enable_tone_mapping) {
    return enable_tone_mapping ? display_color / max(vec3(1.0) - display_color, vec3(0.001)) : display_color;
}
