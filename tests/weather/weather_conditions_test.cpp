// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/weather_conditions.h"

#include <array>

#include <gtest/gtest.h>

namespace vecosim::weather {

namespace {

using Precipitation = osi3::EnvironmentalConditions_Precipitation;
using Fog = osi3::EnvironmentalConditions_Fog;

/// The precipitation classes that describe actual rainfall, in increasing order of intensity.
constexpr std::array<Precipitation, 6> kRainingPrecipitationClasses {
    osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_LIGHT, osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT,
    osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_MODERATE,   osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY,
    osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_HEAVY, osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_EXTREME};

/// The fog classes that reduce the visibility, in decreasing order of visibility.
constexpr std::array<Fog, 7> kReducedVisibilityFogClasses {osi3::EnvironmentalConditions_Fog_FOG_GOOD_VISIBILITY,
                                                           osi3::EnvironmentalConditions_Fog_FOG_MODERATE_VISIBILITY,
                                                           osi3::EnvironmentalConditions_Fog_FOG_POOR_VISIBILITY,
                                                           osi3::EnvironmentalConditions_Fog_FOG_MIST,
                                                           osi3::EnvironmentalConditions_Fog_FOG_LIGHT,
                                                           osi3::EnvironmentalConditions_Fog_FOG_THICK,
                                                           osi3::EnvironmentalConditions_Fog_FOG_DENSE};

}  // namespace

TEST(RainRateFromPrecipitationTest, MapsEveryClassToItsRepresentativeValue) {
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_UNKNOWN), 0.0);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_OTHER), 0.0);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_NONE), 0.0);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_LIGHT), 0.22);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT), 0.97);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_MODERATE), 3.92);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY), 16.6);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_HEAVY), 71.2);
    EXPECT_DOUBLE_EQ(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_EXTREME), 200.0);
}

TEST(RainRateFromPrecipitationTest, IsStrictlyIncreasingAcrossTheRainingClasses) {
    for (size_t index = 1; index < kRainingPrecipitationClasses.size(); ++index) {
        EXPECT_GT(RainRateFromPrecipitation(kRainingPrecipitationClasses.at(index)), RainRateFromPrecipitation(kRainingPrecipitationClasses.at(index - 1)))
            << "at class index " << index;
    }
}

TEST(RainRateFromPrecipitationTest, StaysInsideTheIntervalDocumentedByOsi) {
    // The intervals of osi_environment.proto. The last one is open ended, so only its lower bound
    // is checked below.
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_LIGHT), 0.1);
    EXPECT_LT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_LIGHT), 0.5);
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT), 0.5);
    EXPECT_LT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT), 1.9);
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_MODERATE), 1.9);
    EXPECT_LT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_MODERATE), 8.1);
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY), 8.1);
    EXPECT_LT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY), 34.0);
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_HEAVY), 34.0);
    EXPECT_LT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_HEAVY), 149.0);
    EXPECT_GT(RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_EXTREME), 149.0);
}

TEST(VisibilityFromFogTest, MapsEveryClassToItsRepresentativeValue) {
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_GOOD_VISIBILITY).value(), 20000.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MODERATE_VISIBILITY).value(), 6300.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_POOR_VISIBILITY).value(), 2800.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MIST).value(), 1400.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_LIGHT).value(), 450.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_THICK).value(), 100.0);
    EXPECT_DOUBLE_EQ(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_DENSE).value(), 25.0);
}

TEST(VisibilityFromFogTest, IsAbsentForClearAirClasses) {
    EXPECT_FALSE(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_UNKNOWN).has_value());
    EXPECT_FALSE(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_OTHER).has_value());
    // Excellent visibility is deliberately treated as clear air: its 40 km lower bound would still
    // visibly whiten the sky at the background distance of the haze.
    EXPECT_FALSE(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_EXCELLENT_VISIBILITY).has_value());
}

TEST(VisibilityFromFogTest, IsStrictlyDecreasingAcrossTheReducedVisibilityClasses) {
    for (size_t index = 1; index < kReducedVisibilityFogClasses.size(); ++index) {
        EXPECT_LT(VisibilityFromFog(kReducedVisibilityFogClasses.at(index)).value(), VisibilityFromFog(kReducedVisibilityFogClasses.at(index - 1)).value())
            << "at class index " << index;
    }
}

TEST(VisibilityFromFogTest, StaysInsideTheIntervalDocumentedByOsi) {
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_GOOD_VISIBILITY).value(), 10000.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_GOOD_VISIBILITY).value(), 40000.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MODERATE_VISIBILITY).value(), 4000.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MODERATE_VISIBILITY).value(), 10000.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_POOR_VISIBILITY).value(), 2000.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_POOR_VISIBILITY).value(), 4000.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MIST).value(), 1000.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_MIST).value(), 2000.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_LIGHT).value(), 200.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_LIGHT).value(), 1000.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_THICK).value(), 50.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_THICK).value(), 200.0);
    EXPECT_GT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_DENSE).value(), 0.0);
    EXPECT_LT(VisibilityFromFog(osi3::EnvironmentalConditions_Fog_FOG_DENSE).value(), 50.0);
}

TEST(CloudCoverFromCloudLayerTest, GroupsTheNineOktaLevelsInEqualThirds) {
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_ZERO_OKTAS), CloudCover::kClear);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_ONE_OKTAS), CloudCover::kClear);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_TWO_OKTAS), CloudCover::kClear);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_THREE_OKTAS), CloudCover::kPartlyCloudy);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_FOUR_OKTAS), CloudCover::kPartlyCloudy);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_FIVE_OKTAS), CloudCover::kPartlyCloudy);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SIX_OKTAS), CloudCover::kOvercast);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SEVEN_OKTAS), CloudCover::kOvercast);
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_EIGHT_OKTAS), CloudCover::kOvercast);
}

TEST(CloudCoverFromCloudLayerTest, EachClassCoversExactlyThreeOktaLevels) {
    int clear = 0;
    int partly_cloudy = 0;
    int overcast = 0;
    for (int level = osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_ZERO_OKTAS;
         level <= osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_EIGHT_OKTAS; ++level) {
        const auto cover = CloudCoverFromCloudLayer(static_cast<osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover>(level));
        ASSERT_TRUE(cover.has_value()) << "at okta level " << level;
        clear += static_cast<int>(*cover == CloudCover::kClear);
        partly_cloudy += static_cast<int>(*cover == CloudCover::kPartlyCloudy);
        overcast += static_cast<int>(*cover == CloudCover::kOvercast);
    }
    EXPECT_EQ(clear, 3);
    EXPECT_EQ(partly_cloudy, 3);
    EXPECT_EQ(overcast, 3);
}

TEST(CloudCoverFromCloudLayerTest, ObscuredSkyIsOvercast) {
    // The sky cannot be perceived at all, so the most closed of the three skies is the best match.
    EXPECT_EQ(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SKY_OBSCURED), CloudCover::kOvercast);
}

TEST(CloudCoverFromCloudLayerTest, IsAbsentForLevelsWithoutInformation) {
    EXPECT_FALSE(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_UNKNOWN).has_value());
    EXPECT_FALSE(CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_OTHER).has_value());
}

TEST(WeatherConditionsFromOsiTest, ReadsCloudCover) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.mutable_clouds()->set_fractional_cloud_cover(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SEVEN_OKTAS);

    const auto conditions = WeatherConditionsFromOsi(environmental_conditions);

    ASSERT_TRUE(conditions.cloud_cover.has_value());
    EXPECT_EQ(conditions.cloud_cover.value(), CloudCover::kOvercast);
}

TEST(WeatherConditionsFromOsiTest, CloudCoverIsAbsentWithoutACloudLayer) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.set_precipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT);

    EXPECT_FALSE(WeatherConditionsFromOsi(environmental_conditions).cloud_cover.has_value());
}

TEST(WeatherConditionsFromOsiTest, CloudCoverIsAbsentForAnUnknownLevel) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.mutable_clouds()->set_fractional_cloud_cover(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_UNKNOWN);

    EXPECT_FALSE(WeatherConditionsFromOsi(environmental_conditions).cloud_cover.has_value());
}

TEST(WeatherConditionsFromOsiTest, DefaultConstructedConditionsAreNeutral) {
    const osi3::EnvironmentalConditions environmental_conditions;

    const auto conditions = WeatherConditionsFromOsi(environmental_conditions);

    EXPECT_DOUBLE_EQ(conditions.rain_rate_mm_per_hour, 0.0);
    EXPECT_FALSE(conditions.fog_visibility_meters.has_value());
    EXPECT_FALSE(conditions.cloud_cover.has_value());
    EXPECT_FALSE(conditions.has_wind);
    EXPECT_DOUBLE_EQ(conditions.wind_speed_m_per_s, 0.0);
    EXPECT_DOUBLE_EQ(conditions.wind_origin_direction_rad, 0.0);
}

TEST(WeatherConditionsFromOsiTest, ReadsPrecipitationAndFog) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.set_precipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY);
    environmental_conditions.set_fog(osi3::EnvironmentalConditions_Fog_FOG_MIST);

    const auto conditions = WeatherConditionsFromOsi(environmental_conditions);

    EXPECT_DOUBLE_EQ(conditions.rain_rate_mm_per_hour, 16.6);
    ASSERT_TRUE(conditions.fog_visibility_meters.has_value());
    EXPECT_DOUBLE_EQ(conditions.fog_visibility_meters.value(), 1400.0);
}

TEST(WeatherConditionsFromOsiTest, ReadsWind) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.mutable_wind()->set_speed(7.5);
    environmental_conditions.mutable_wind()->set_origin_direction(1.25);

    const auto conditions = WeatherConditionsFromOsi(environmental_conditions);

    EXPECT_TRUE(conditions.has_wind);
    EXPECT_DOUBLE_EQ(conditions.wind_speed_m_per_s, 7.5);
    EXPECT_DOUBLE_EQ(conditions.wind_origin_direction_rad, 1.25);
}

TEST(WeatherConditionsFromOsiTest, ReportsNoWindWhenTheFieldIsAbsent) {
    osi3::EnvironmentalConditions environmental_conditions;
    environmental_conditions.set_precipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT);

    const auto conditions = WeatherConditionsFromOsi(environmental_conditions);

    EXPECT_FALSE(conditions.has_wind);
    EXPECT_DOUBLE_EQ(conditions.wind_speed_m_per_s, 0.0);
}

}  // namespace vecosim::weather
