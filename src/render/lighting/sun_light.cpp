// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/lighting/sun_light.h"

#include <cmath>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

namespace vecosim::render {

namespace {

/// Intensity used in the ambient mode, which shows the materials without a directional light.
constexpr float kAmbientIntensity = 5.0F;

}  // namespace

glm::vec3 BakedSkySunDirection(const SkyType sky_type) {
    // Measured from the sun of each sky HDRI, here in the OSI frame (x forward, y left, z up).
    switch (sky_type) {
        case SkyType::kClear:
            return {-0.516231F, -0.705057F, 0.48621F};
        case SkyType::kPartiallyCloudy:
            return {-0.430682F, -0.590114F, 0.682846F};
        case SkyType::kFullyClouded:
            return {-0.566721F, -0.791713F, 0.228072F};
    }
    return {-0.516231F, -0.705057F, 0.48621F};
}

glm::vec3 SunDirectionFromAngles(const float elevation_degrees, const float azimuth_degrees) {
    const float azimuth = glm::radians(azimuth_degrees);
    const float elevation = glm::radians(elevation_degrees);
    const auto sin_phi = std::sin(azimuth);
    const auto cos_phi = std::cos(azimuth);
    const auto sin_theta = std::sin(elevation);
    const auto cos_theta = std::cos(elevation);
    // Already unit length; normalized anyway so that the contract holds regardless of rounding.
    return glm::normalize(glm::vec3 {sin_phi * cos_theta, cos_theta * cos_phi, sin_theta});
}

glm::vec3 SunDirection(const SunLightRequest& sun, const std::optional<SkyType> shown_sky) {
    if (shown_sky) {
        return BakedSkySunDirection(*shown_sky);
    }
    return SunDirectionFromAngles(sun.elevation_degrees, sun.azimuth_degrees);
}

glm::vec3 CameraLightDirection(const glm::vec3& camera_eye, const glm::vec3& camera_center) {
    constexpr float kMinimumDistance = 1e-6F;
    const glm::vec3 offset = camera_eye - camera_center;
    // Without a view direction (eye at the target), light from above instead of a NaN direction.
    return glm::length(offset) < kMinimumDistance ? glm::vec3(0.0F, 0.0F, 1.0F) : glm::normalize(offset);
}

glm::vec3 SunIntensity(const SunLightRequest& sun) {
    if (sun.is_ambient) {
        return glm::vec3 {kAmbientIntensity};
    }
    return sun.light_color * sun.intensity_factor;
}

SunLight ComputeSunLight(const LightSettings& settings, const std::optional<SkyType> shown_sky, const glm::vec3& camera_eye, const glm::vec3& camera_center) {
    SunLight light;
    light.direction = settings.light_from_camera ? CameraLightDirection(camera_eye, camera_center) : SunDirection(settings.sun, shown_sky);
    light.intensity = SunIntensity(settings.sun);
    return light;
}

}  // namespace vecosim::render
