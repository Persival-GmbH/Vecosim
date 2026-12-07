// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_WEATHER_WEATHER_PARAMETERS_H_
#define VECOSIM_WEATHER_WEATHER_PARAMETERS_H_

#include <glm/glm.hpp>

#include "weather/weather_conditions.h"

namespace vecosim::weather {

/**
 * @struct WeatherRenderSettings
 * @brief Tuning constants of the weather visualization.
 *
 * These are artistic parameters that no OSI field provides. They are grouped in a struct instead of
 * being hard coded so that MakeWeatherParameters() stays a pure function and the values can be
 * varied in unit tests.
 */
struct WeatherRenderSettings {
    float max_particle_count = 50000.0F;             ///< Hard cap on the number of streak instances, for performance.
    float reference_rain_rate_mm_per_hour = 200.0F;  ///< Rain rate that maps to full visual intensity.
    float exposure_seconds = 0.03F;                  ///< Virtual shutter time defining the motion blur streak length.
    float min_streak_length_meters = 0.05F;          ///< Lower clamp of the streak length.
    float max_streak_length_meters = 0.60F;          ///< Upper clamp of the streak length.
    float streak_width_meters = 0.012F;              ///< World space streak width.
    float min_streak_alpha = 0.15F;                  ///< Peak opacity of a streak at the lowest rain rate.
    float max_streak_alpha = 0.45F;                  ///< Peak opacity of a streak at the reference rain rate.
    float box_radius_meters = 25.0F;                 ///< Horizontal half extent of the particle box around the camera.
    float box_height_meters = 18.0F;                 ///< Vertical half extent of the particle box around the camera.
    float haze_scale_height_meters = 250.0F;         ///< Height at which the haze density has dropped to 1/e.
    float default_slant_m_per_s = 1.0F;              ///< Horizontal streak drift used when the trace carries no wind.
};

/**
 * @struct WeatherParameters
 * @brief Everything the weather renderer needs for one frame, ready to be uploaded as uniforms.
 *
 * All positions and vectors are in the OSI world frame (x east, y north, z up).
 */
struct WeatherParameters {
    bool haze_enabled = false;              ///< True if the atmospheric haze pass must run.
    float extinction_per_meter = 0.0F;      ///< Combined fog and rain extinction coefficient at ground level, in 1/m.
    float haze_scale_height_meters = 0.0F;  ///< Height at which the haze density has dropped to 1/e.

    bool rain_enabled = false;          ///< True if the rain streak pass must run.
    int particle_count = 0;             ///< Number of rain streak instances to draw.
    glm::vec3 fall_velocity {0.0F};     ///< Streak velocity in the OSI world frame, in m/s. The z component is negative.
    float streak_length_meters = 0.0F;  ///< Motion blur length of one streak.
    float streak_width_meters = 0.0F;   ///< World space width of one streak.
    float streak_alpha = 0.0F;          ///< Peak opacity of one streak.
    glm::vec3 box_half_extent {0.0F};   ///< Half extent of the camera following particle box, in meters.
};

/**
 * @brief Converts a meteorological optical range into an extinction coefficient.
 *
 * Uses the Koschmieder relation @f$ \sigma = -\ln(0.02) / V \approx 3.912 / V @f$, that is, the
 * distance at which the contrast of a black object against the horizon drops to the 2 % threshold
 * the meteorological optical range is defined by.
 *
 * @param visibility_meters The meteorological optical range.
 * @return The extinction coefficient in 1/m, or 0 for a non-positive visibility.
 */
float ExtinctionFromVisibility(double visibility_meters);

/**
 * @brief Converts a rain rate into the extinction coefficient it causes.
 *
 * Uses the empirical power law @f$ \sigma\,[1/km] = 0.21 \cdot R^{0.74} @f$ with @f$ R @f$ in mm/h,
 * which reproduces the roughly 800 m visibility of very heavy rain and the roughly 7 km visibility
 * of moderate rain.
 *
 * @param rain_rate_mm_per_hour The rain rate.
 * @return The extinction coefficient in 1/m, or 0 for a non-positive rain rate.
 */
float ExtinctionFromRainRate(double rain_rate_mm_per_hour);

/**
 * @brief Computes the terminal fall speed of the median volume raindrop of a rain rate.
 *
 * Combines the Marshall-Palmer median volume diameter @f$ D_0 = 0.9 \cdot R^{0.21} @f$ mm with the
 * Atlas terminal velocity @f$ v = 9.65 - 10.3 \cdot e^{-0.6 D} @f$ m/s.
 *
 * @param rain_rate_mm_per_hour The rain rate.
 * @return The fall speed in m/s, or 0 for a non-positive rain rate.
 */
float FallSpeedFromRainRate(double rain_rate_mm_per_hour);

/**
 * @brief Computes the horizontal streak drift caused by the wind, in the OSI world frame.
 *
 * The OSI wind direction is the direction the wind originates from, counted counterclockwise with 0
 * pointing north (+y), so the direction it blows towards is the negated origin vector.
 *
 * @param conditions The weather of the frame.
 * @param settings The tuning constants, providing the fallback slant when the trace carries no wind.
 * @return The horizontal velocity of the streaks in m/s, with a zero z component.
 */
glm::vec3 WindDrift(const WeatherConditions& conditions, const WeatherRenderSettings& settings);

/**
 * @brief Maps the weather of one frame to the parameters of the weather renderer.
 *
 * @param conditions The physical weather of the frame.
 * @param settings The tuning constants of the visualization.
 * @return The render parameters. Both effects are disabled if the weather is neutral.
 */
WeatherParameters MakeWeatherParameters(const WeatherConditions& conditions, const WeatherRenderSettings& settings = {});

/**
 * @brief Computes the advection offset of the rain field at an animation time, wrapped into one particle box period.
 *
 * The offset is wrapped in double precision, because the unwrapped product of fall velocity and animation time exceeds
 * the resolution of a 32 bit float within minutes of playback and would make the rain visibly quantize.
 *
 * @param fall_velocity The streak velocity in m/s.
 * @param box_half_extent The half extent of the particle box in meters.
 * @param animation_seconds The animation time in seconds.
 * @return The offset in meters, each component inside [0, 2 * half extent); zero if the box is empty.
 */
glm::vec3 WrappedRainDrift(const glm::vec3& fall_velocity, const glm::vec3& box_half_extent, double animation_seconds);

}  // namespace vecosim::weather

#endif  // VECOSIM_WEATHER_WEATHER_PARAMETERS_H_
