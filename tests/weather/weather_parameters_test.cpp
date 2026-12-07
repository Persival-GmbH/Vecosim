// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/weather_parameters.h"

#include <array>
#include <cmath>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

namespace vecosim::weather {

namespace {

constexpr float kTolerance = 1e-5F;
constexpr double kPi = glm::pi<double>();

/// Representative rain rates of the OSI precipitation classes, in increasing order.
constexpr std::array<double, 6> kRainRates {0.22, 0.97, 3.92, 16.6, 71.2, 200.0};

/**
 * @brief Builds weather conditions describing rain without fog and without wind.
 *
 * @param rain_rate_mm_per_hour The rain rate.
 * @return The weather conditions.
 */
WeatherConditions RainOnly(const double rain_rate_mm_per_hour) {
    WeatherConditions conditions;
    conditions.rain_rate_mm_per_hour = rain_rate_mm_per_hour;
    return conditions;
}

/**
 * @brief Builds weather conditions describing fog without rain and without wind.
 *
 * @param visibility_meters The meteorological optical range.
 * @return The weather conditions.
 */
WeatherConditions FogOnly(const double visibility_meters) {
    WeatherConditions conditions;
    conditions.fog_visibility_meters = visibility_meters;
    return conditions;
}

/**
 * @brief Builds weather conditions describing wind.
 *
 * @param speed_m_per_s The wind speed.
 * @param origin_direction_rad The direction the wind comes from.
 * @return The weather conditions.
 */
WeatherConditions WindOnly(const double speed_m_per_s, const double origin_direction_rad) {
    WeatherConditions conditions;
    conditions.has_wind = true;
    conditions.wind_speed_m_per_s = speed_m_per_s;
    conditions.wind_origin_direction_rad = origin_direction_rad;
    return conditions;
}

}  // namespace

TEST(ExtinctionFromVisibilityTest, UsesTheKoschmiederRelation) {
    EXPECT_NEAR(ExtinctionFromVisibility(1000.0), 3.912e-3F, 1e-9F);
    EXPECT_NEAR(ExtinctionFromVisibility(100.0), 3.912e-2F, 1e-8F);
}

TEST(ExtinctionFromVisibilityTest, IsZeroForNonPositiveVisibility) {
    EXPECT_FLOAT_EQ(ExtinctionFromVisibility(0.0), 0.0F);
    EXPECT_FLOAT_EQ(ExtinctionFromVisibility(-1.0), 0.0F);
}

TEST(ExtinctionFromVisibilityTest, DecreasesWithIncreasingVisibility) {
    EXPECT_GT(ExtinctionFromVisibility(25.0), ExtinctionFromVisibility(100.0));
    EXPECT_GT(ExtinctionFromVisibility(100.0), ExtinctionFromVisibility(1400.0));
    EXPECT_GT(ExtinctionFromVisibility(1400.0), ExtinctionFromVisibility(20000.0));
}

TEST(ExtinctionFromRainRateTest, IsZeroWithoutRain) {
    EXPECT_FLOAT_EQ(ExtinctionFromRainRate(0.0), 0.0F);
    EXPECT_FLOAT_EQ(ExtinctionFromRainRate(-1.0), 0.0F);
}

TEST(ExtinctionFromRainRateTest, IsStrictlyIncreasingWithTheRainRate) {
    for (size_t index = 1; index < kRainRates.size(); ++index) {
        EXPECT_GT(ExtinctionFromRainRate(kRainRates.at(index)), ExtinctionFromRainRate(kRainRates.at(index - 1))) << "at rain rate index " << index;
    }
}

TEST(ExtinctionFromRainRateTest, ReproducesTheVisibilityReportedInLiterature) {
    // Meteorological optical range implied by the extinction, using the Koschmieder relation.
    const float very_heavy_visibility = 3.912F / ExtinctionFromRainRate(71.2);
    EXPECT_GT(very_heavy_visibility, 700.0F);
    EXPECT_LT(very_heavy_visibility, 950.0F);

    const float moderate_visibility = 3.912F / ExtinctionFromRainRate(3.92);
    EXPECT_GT(moderate_visibility, 6000.0F);
    EXPECT_LT(moderate_visibility, 8000.0F);
}

TEST(FallSpeedFromRainRateTest, IsZeroWithoutRain) {
    EXPECT_FLOAT_EQ(FallSpeedFromRainRate(0.0), 0.0F);
    EXPECT_FLOAT_EQ(FallSpeedFromRainRate(-1.0), 0.0F);
}

TEST(FallSpeedFromRainRateTest, StaysInThePhysicalRangeForEveryClass) {
    for (const double rain_rate : kRainRates) {
        // Drizzle sized drops fall at roughly 2.5 m/s, and the Atlas relation approaches 9.65 m/s
        // asymptotically for the largest drops.
        EXPECT_GT(FallSpeedFromRainRate(rain_rate), 2.0F) << "at rain rate " << rain_rate;
        EXPECT_LT(FallSpeedFromRainRate(rain_rate), 9.65F) << "at rain rate " << rain_rate;
    }
}

TEST(FallSpeedFromRainRateTest, MatchesThePublishedTerminalVelocities) {
    EXPECT_NEAR(FallSpeedFromRainRate(0.22), 2.7F, 0.2F);   // ~0.65 mm drizzle drops
    EXPECT_NEAR(FallSpeedFromRainRate(16.6), 5.8F, 0.2F);   // ~1.6 mm drops in heavy rain
    EXPECT_NEAR(FallSpeedFromRainRate(200.0), 7.7F, 0.2F);  // ~2.7 mm drops in extreme rain
}

TEST(FallSpeedFromRainRateTest, IsStrictlyIncreasingWithTheRainRate) {
    for (size_t index = 1; index < kRainRates.size(); ++index) {
        EXPECT_GT(FallSpeedFromRainRate(kRainRates.at(index)), FallSpeedFromRainRate(kRainRates.at(index - 1))) << "at rain rate index " << index;
    }
}

TEST(WindDriftTest, WindFromNorthBlowsTowardsSouth) {
    // OSI +y is north, so a wind from the north blows towards -y.
    const auto drift = WindDrift(WindOnly(5.0, 0.0), {});

    EXPECT_NEAR(drift.x, 0.0F, kTolerance);
    EXPECT_NEAR(drift.y, -5.0F, kTolerance);
    EXPECT_NEAR(drift.z, 0.0F, kTolerance);
}

TEST(WindDriftTest, WindFromWestBlowsTowardsEast) {
    const auto drift = WindDrift(WindOnly(5.0, kPi / 2.0), {});

    EXPECT_NEAR(drift.x, 5.0F, kTolerance);
    EXPECT_NEAR(drift.y, 0.0F, kTolerance);
    EXPECT_NEAR(drift.z, 0.0F, kTolerance);
}

TEST(WindDriftTest, WindFromSouthBlowsTowardsNorth) {
    const auto drift = WindDrift(WindOnly(5.0, kPi), {});

    EXPECT_NEAR(drift.x, 0.0F, kTolerance);
    EXPECT_NEAR(drift.y, 5.0F, kTolerance);
    EXPECT_NEAR(drift.z, 0.0F, kTolerance);
}

TEST(WindDriftTest, WindFromEastBlowsTowardsWest) {
    const auto drift = WindDrift(WindOnly(5.0, 3.0 * kPi / 2.0), {});

    EXPECT_NEAR(drift.x, -5.0F, kTolerance);
    EXPECT_NEAR(drift.y, 0.0F, kTolerance);
    EXPECT_NEAR(drift.z, 0.0F, kTolerance);
}

TEST(WindDriftTest, MagnitudeEqualsTheWindSpeed) {
    for (const double angle : {0.3, 1.1, 2.7, 4.9, 6.0}) {
        EXPECT_NEAR(glm::length(WindDrift(WindOnly(12.5, angle), {})), 12.5F, 1e-4F) << "at angle " << angle;
    }
}

TEST(WindDriftTest, HasNoVerticalComponent) {
    EXPECT_FLOAT_EQ(WindDrift(WindOnly(9.0, 2.2), {}).z, 0.0F);
    EXPECT_FLOAT_EQ(WindDrift({}, {}).z, 0.0F);
}

TEST(WindDriftTest, FallsBackToTheFixedSlantWithoutWind) {
    WeatherRenderSettings settings;
    settings.default_slant_m_per_s = 2.5F;

    EXPECT_FLOAT_EQ(WindDrift({}, settings).x, 2.5F);
    EXPECT_FLOAT_EQ(WindDrift(WindOnly(0.0, 1.0), settings).x, 2.5F);
}

TEST(MakeWeatherParametersTest, NeutralWeatherDisablesBothEffects) {
    const auto parameters = MakeWeatherParameters({});

    EXPECT_FALSE(parameters.haze_enabled);
    EXPECT_FALSE(parameters.rain_enabled);
    EXPECT_EQ(parameters.particle_count, 0);
    EXPECT_FLOAT_EQ(parameters.extinction_per_meter, 0.0F);
}

TEST(MakeWeatherParametersTest, RainWithoutFogStillEnablesTheHaze) {
    const auto parameters = MakeWeatherParameters(RainOnly(16.6));

    EXPECT_TRUE(parameters.rain_enabled);
    EXPECT_TRUE(parameters.haze_enabled);
    EXPECT_GT(parameters.extinction_per_meter, 0.0F);
}

TEST(MakeWeatherParametersTest, FogWithoutRainEnablesOnlyTheHaze) {
    const auto parameters = MakeWeatherParameters(FogOnly(1400.0));

    EXPECT_FALSE(parameters.rain_enabled);
    EXPECT_EQ(parameters.particle_count, 0);
    EXPECT_TRUE(parameters.haze_enabled);
    EXPECT_GT(parameters.extinction_per_meter, 0.0F);
}

TEST(MakeWeatherParametersTest, CombinesFogAndRainExtinctionAdditively) {
    WeatherConditions conditions = RainOnly(16.6);
    conditions.fog_visibility_meters = 1400.0;

    const float combined = MakeWeatherParameters(conditions).extinction_per_meter;
    const float rain_only = MakeWeatherParameters(RainOnly(16.6)).extinction_per_meter;
    const float fog_only = MakeWeatherParameters(FogOnly(1400.0)).extinction_per_meter;

    EXPECT_FLOAT_EQ(combined, rain_only + fog_only);
}

TEST(MakeWeatherParametersTest, ParticleCountIsStrictlyIncreasingWithTheRainRate) {
    for (size_t index = 1; index < kRainRates.size(); ++index) {
        const int current = MakeWeatherParameters(RainOnly(kRainRates.at(index))).particle_count;
        const int previous = MakeWeatherParameters(RainOnly(kRainRates.at(index - 1))).particle_count;
        EXPECT_GT(current, previous) << "at rain rate index " << index;
    }
}

TEST(MakeWeatherParametersTest, ParticleCountNeverExceedsTheCap) {
    const WeatherRenderSettings settings;

    EXPECT_LE(MakeWeatherParameters(RainOnly(200.0), settings).particle_count, static_cast<int>(settings.max_particle_count));
    EXPECT_LE(MakeWeatherParameters(RainOnly(10000.0), settings).particle_count, static_cast<int>(settings.max_particle_count));
}

TEST(MakeWeatherParametersTest, ParticleCountRespectsACustomCap) {
    WeatherRenderSettings settings;
    settings.max_particle_count = 1000.0F;

    EXPECT_EQ(MakeWeatherParameters(RainOnly(10000.0), settings).particle_count, 1000);
}

TEST(MakeWeatherParametersTest, FallVelocityPointsDownwards) { EXPECT_LT(MakeWeatherParameters(RainOnly(3.92)).fall_velocity.z, 0.0F); }

TEST(MakeWeatherParametersTest, StreakLengthIsClampedToTheConfiguredRange) {
    WeatherRenderSettings settings;
    settings.min_streak_length_meters = 0.2F;
    settings.max_streak_length_meters = 0.3F;

    settings.exposure_seconds = 0.0001F;  // Would be far below the lower clamp.
    EXPECT_FLOAT_EQ(MakeWeatherParameters(RainOnly(3.92), settings).streak_length_meters, 0.2F);

    settings.exposure_seconds = 10.0F;  // Would be far above the upper clamp.
    EXPECT_FLOAT_EQ(MakeWeatherParameters(RainOnly(3.92), settings).streak_length_meters, 0.3F);
}

TEST(MakeWeatherParametersTest, StreakAlphaIsMonotonicAndBounded) {
    const WeatherRenderSettings settings;
    float previous_alpha = 0.0F;
    for (const double rain_rate : kRainRates) {
        const float alpha = MakeWeatherParameters(RainOnly(rain_rate), settings).streak_alpha;
        EXPECT_GT(alpha, previous_alpha) << "at rain rate " << rain_rate;
        EXPECT_GE(alpha, settings.min_streak_alpha);
        EXPECT_LE(alpha, settings.max_streak_alpha);
        previous_alpha = alpha;
    }
}

TEST(MakeWeatherParametersTest, RainDrivesTheStreakVelocityWithTheWind) {
    WeatherConditions conditions = WindOnly(4.0, kPi / 2.0);  // From west, blowing east.
    conditions.rain_rate_mm_per_hour = 16.6;

    const auto parameters = MakeWeatherParameters(conditions);

    EXPECT_NEAR(parameters.fall_velocity.x, 4.0F, kTolerance);
    EXPECT_NEAR(parameters.fall_velocity.y, 0.0F, kTolerance);
    EXPECT_LT(parameters.fall_velocity.z, 0.0F);
}

TEST(MakeWeatherParametersTest, BoxHalfExtentComesFromTheSettings) {
    WeatherRenderSettings settings;
    settings.box_radius_meters = 30.0F;
    settings.box_height_meters = 12.0F;

    const auto parameters = MakeWeatherParameters(RainOnly(3.92), settings);

    EXPECT_FLOAT_EQ(parameters.box_half_extent.x, 30.0F);
    EXPECT_FLOAT_EQ(parameters.box_half_extent.y, 30.0F);
    EXPECT_FLOAT_EQ(parameters.box_half_extent.z, 12.0F);
}

TEST(WrappedRainDriftTest, IsTheUnwrappedDriftWithinTheFirstPeriod) {
    const glm::vec3 drift = WrappedRainDrift({1.0F, 0.0F, -6.0F}, {25.0F, 25.0F, 18.0F}, 2.0);

    EXPECT_NEAR(drift.x, 2.0F, kTolerance);
    EXPECT_NEAR(drift.y, 0.0F, kTolerance);
    EXPECT_NEAR(drift.z, 36.0F - 12.0F, kTolerance);  // -12 wrapped into [0, 36)
}

TEST(WrappedRainDriftTest, StaysInsideOneBoxPeriod) {
    const glm::vec3 half_extent {25.0F, 25.0F, 18.0F};
    for (const double seconds : {0.0, 1.5, 60.0, 3600.0, 86400.0 * 365.0}) {
        const glm::vec3 drift = WrappedRainDrift({3.0F, -2.0F, -7.5F}, half_extent, seconds);
        for (int axis = 0; axis < 3; ++axis) {
            EXPECT_GE(drift[axis], 0.0F) << "at " << seconds << " s, axis " << axis;
            EXPECT_LE(drift[axis], 2.0F * half_extent[axis]) << "at " << seconds << " s, axis " << axis;
        }
    }
}

// The unwrapped product is far beyond float precision after a long playback; the double wrap keeps it exact.
TEST(WrappedRainDriftTest, IsPreciseAfterALongPlayback) {
    const double seconds = 1.0e6 + 0.25;  // the unwrapped drift of 4 m/s is 4e6 m, where a float resolves only 0.25 m
    const glm::vec3 drift = WrappedRainDrift({4.0F, 0.0F, 0.0F}, {25.0F, 25.0F, 18.0F}, seconds);

    EXPECT_NEAR(drift.x, 1.0F, 1e-3F);  // 4000001 m modulo 50 m
}

TEST(WrappedRainDriftTest, IsZeroForAnEmptyBox) { EXPECT_EQ(WrappedRainDrift({1.0F, 2.0F, 3.0F}, glm::vec3(0.0F), 10.0), glm::vec3(0.0F)); }

}  // namespace vecosim::weather
