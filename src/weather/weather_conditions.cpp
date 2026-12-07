// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/weather_conditions.h"

namespace vecosim::weather {

namespace {

// Representative rain rates in mm/h, the geometric mean of each interval documented in
// osi_environment.proto. PRECIPITATION_EXTREME is open ended and is capped at a value that is
// already an order of magnitude above the heaviest rainfall commonly recorded.
constexpr double kRainRateVeryLight = 0.22;  // interval [0.1, 0.5)
constexpr double kRainRateLight = 0.97;      // interval [0.5, 1.9)
constexpr double kRainRateModerate = 3.92;   // interval [1.9, 8.1)
constexpr double kRainRateHeavy = 16.6;      // interval [8.1, 34)
constexpr double kRainRateVeryHeavy = 71.2;  // interval [34, 149)
constexpr double kRainRateExtreme = 200.0;   // interval [149, infinity)

// Representative meteorological optical ranges in meters, the geometric mean of each interval
// documented in osi_environment.proto.
constexpr double kVisibilityGood = 20000.0;     // interval [10000, 40000)
constexpr double kVisibilityModerate = 6300.0;  // interval [4000, 10000)
constexpr double kVisibilityPoor = 2800.0;      // interval [2000, 4000)
constexpr double kVisibilityMist = 1400.0;      // interval [1000, 2000)
constexpr double kVisibilityLightFog = 450.0;   // interval [200, 1000)
constexpr double kVisibilityThickFog = 100.0;   // interval [50, 200)
constexpr double kVisibilityDenseFog = 25.0;    // interval [0, 50)

}  // namespace

double RainRateFromPrecipitation(const osi3::EnvironmentalConditions_Precipitation precipitation) {
    switch (precipitation) {
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_LIGHT:
            return kRainRateVeryLight;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_LIGHT:
            return kRainRateLight;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_MODERATE:
            return kRainRateModerate;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY:
            return kRainRateHeavy;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_VERY_HEAVY:
            return kRainRateVeryHeavy;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_EXTREME:
            return kRainRateExtreme;
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_UNKNOWN:
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_OTHER:
        case osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_NONE:
        default:
            return 0.0;
    }
}

std::optional<double> VisibilityFromFog(const osi3::EnvironmentalConditions_Fog fog) {
    switch (fog) {
        case osi3::EnvironmentalConditions_Fog_FOG_GOOD_VISIBILITY:
            return kVisibilityGood;
        case osi3::EnvironmentalConditions_Fog_FOG_MODERATE_VISIBILITY:
            return kVisibilityModerate;
        case osi3::EnvironmentalConditions_Fog_FOG_POOR_VISIBILITY:
            return kVisibilityPoor;
        case osi3::EnvironmentalConditions_Fog_FOG_MIST:
            return kVisibilityMist;
        case osi3::EnvironmentalConditions_Fog_FOG_LIGHT:
            return kVisibilityLightFog;
        case osi3::EnvironmentalConditions_Fog_FOG_THICK:
            return kVisibilityThickFog;
        case osi3::EnvironmentalConditions_Fog_FOG_DENSE:
            return kVisibilityDenseFog;
        case osi3::EnvironmentalConditions_Fog_FOG_UNKNOWN:
        case osi3::EnvironmentalConditions_Fog_FOG_OTHER:
        case osi3::EnvironmentalConditions_Fog_FOG_EXCELLENT_VISIBILITY:
        default:
            return std::nullopt;
    }
}

std::optional<CloudCover> CloudCoverFromCloudLayer(const osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover fractional_cloud_cover) {
    switch (fractional_cloud_cover) {
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_ZERO_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_ONE_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_TWO_OKTAS:
            return CloudCover::kClear;
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_THREE_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_FOUR_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_FIVE_OKTAS:
            return CloudCover::kPartlyCloudy;
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SIX_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SEVEN_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_EIGHT_OKTAS:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_SKY_OBSCURED:
            return CloudCover::kOvercast;
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_UNKNOWN:
        case osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_OTHER:
        default:
            return std::nullopt;
    }
}

WeatherConditions WeatherConditionsFromOsi(const osi3::EnvironmentalConditions& environmental_conditions) {
    WeatherConditions conditions;
    conditions.rain_rate_mm_per_hour = RainRateFromPrecipitation(environmental_conditions.precipitation());
    conditions.fog_visibility_meters = VisibilityFromFog(environmental_conditions.fog());
    if (environmental_conditions.has_clouds()) {
        conditions.cloud_cover = CloudCoverFromCloudLayer(environmental_conditions.clouds().fractional_cloud_cover());
    }
    if (environmental_conditions.has_wind()) {
        conditions.has_wind = true;
        conditions.wind_speed_m_per_s = environmental_conditions.wind().speed();
        conditions.wind_origin_direction_rad = environmental_conditions.wind().origin_direction();
    }
    return conditions;
}

}  // namespace vecosim::weather
