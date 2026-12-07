// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/weather_parameters.h"

#include <algorithm>
#include <cmath>

namespace vecosim::weather {

namespace {

// -ln(0.02): the 2 % contrast threshold the meteorological optical range is defined by.
constexpr double kKoschmiederConstant = 3.912;

// sigma [1/m] = 0.21e-3 * R^0.74 with R in mm/h.
constexpr double kRainExtinctionCoefficient = 0.21e-3;
constexpr double kRainExtinctionExponent = 0.74;

// Marshall-Palmer median volume diameter D0 [mm] = 0.9 * R^0.21.
constexpr double kMedianDiameterCoefficient = 0.9;
constexpr double kMedianDiameterExponent = 0.21;

// Atlas terminal velocity v [m/s] = 9.65 - 10.3 * exp(-0.6 * D) with D in mm.
constexpr double kTerminalVelocityAsymptote = 9.65;
constexpr double kTerminalVelocityAmplitude = 10.3;
constexpr double kTerminalVelocityDecay = 0.6;

// Below this the haze is not distinguishable from clear air and the pass is skipped.
constexpr float kMinVisibleExtinction = 1e-5F;

}  // namespace

float ExtinctionFromVisibility(const double visibility_meters) {
    if (visibility_meters <= 0.0) {
        return 0.0F;
    }
    return static_cast<float>(kKoschmiederConstant / visibility_meters);
}

float ExtinctionFromRainRate(const double rain_rate_mm_per_hour) {
    if (rain_rate_mm_per_hour <= 0.0) {
        return 0.0F;
    }
    return static_cast<float>(kRainExtinctionCoefficient * std::pow(rain_rate_mm_per_hour, kRainExtinctionExponent));
}

float FallSpeedFromRainRate(const double rain_rate_mm_per_hour) {
    if (rain_rate_mm_per_hour <= 0.0) {
        return 0.0F;
    }
    const double median_diameter_mm = kMedianDiameterCoefficient * std::pow(rain_rate_mm_per_hour, kMedianDiameterExponent);
    const double fall_speed = kTerminalVelocityAsymptote - kTerminalVelocityAmplitude * std::exp(-kTerminalVelocityDecay * median_diameter_mm);
    return static_cast<float>(std::max(fall_speed, 0.0));
}

glm::vec3 WindDrift(const WeatherConditions& conditions, const WeatherRenderSettings& settings) {
    if (!conditions.has_wind || conditions.wind_speed_m_per_s <= 0.0) {
        return {settings.default_slant_m_per_s, 0.0F, 0.0F};  // Gentle fixed slant, purely cosmetic.
    }
    const auto angle = static_cast<float>(conditions.wind_origin_direction_rad);
    const auto speed = static_cast<float>(conditions.wind_speed_m_per_s);
    // Origin direction in the OSI ground plane, where x is east and y is north:
    // 0 -> +y (north), pi/2 -> -x (west). The wind blows towards the opposite direction.
    const glm::vec2 blows_towards = -glm::vec2(-std::sin(angle), std::cos(angle)) * speed;
    return {blows_towards.x, blows_towards.y, 0.0F};
}

WeatherParameters MakeWeatherParameters(const WeatherConditions& conditions, const WeatherRenderSettings& settings) {
    WeatherParameters parameters;

    parameters.extinction_per_meter = ExtinctionFromRainRate(conditions.rain_rate_mm_per_hour) +
                                      (conditions.fog_visibility_meters.has_value() ? ExtinctionFromVisibility(*conditions.fog_visibility_meters) : 0.0F);
    parameters.haze_scale_height_meters = settings.haze_scale_height_meters;
    parameters.haze_enabled = parameters.extinction_per_meter > kMinVisibleExtinction;

    if (conditions.rain_rate_mm_per_hour <= 0.0) {
        return parameters;
    }

    // The square root keeps all precipitation classes visually distinct instead of letting the
    // heaviest ones collapse onto the particle cap.
    const float intensity = std::clamp(std::sqrt(static_cast<float>(conditions.rain_rate_mm_per_hour) / settings.reference_rain_rate_mm_per_hour), 0.0F, 1.0F);

    parameters.particle_count = static_cast<int>(std::lround(settings.max_particle_count * intensity));
    parameters.rain_enabled = parameters.particle_count > 0;
    parameters.streak_alpha = glm::mix(settings.min_streak_alpha, settings.max_streak_alpha, intensity);
    parameters.streak_width_meters = settings.streak_width_meters;
    parameters.box_half_extent = {settings.box_radius_meters, settings.box_radius_meters, settings.box_height_meters};

    parameters.fall_velocity = WindDrift(conditions, settings) + glm::vec3(0.0F, 0.0F, -FallSpeedFromRainRate(conditions.rain_rate_mm_per_hour));
    parameters.streak_length_meters =
        std::clamp(glm::length(parameters.fall_velocity) * settings.exposure_seconds, settings.min_streak_length_meters, settings.max_streak_length_meters);

    return parameters;
}

glm::vec3 WrappedRainDrift(const glm::vec3& fall_velocity, const glm::vec3& box_half_extent, const double animation_seconds) {
    const auto span = glm::dvec3(box_half_extent) * 2.0;
    if (span.x <= 0.0 || span.y <= 0.0 || span.z <= 0.0) {
        return glm::vec3(0.0F);
    }
    const glm::dvec3 wrapped_drift = glm::mod(glm::dvec3(fall_velocity) * animation_seconds, span);
    return {wrapped_drift};
}

}  // namespace vecosim::weather
