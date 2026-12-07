// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_WEATHER_WEATHER_CONDITIONS_H_
#define VECOSIM_WEATHER_WEATHER_CONDITIONS_H_

#include <cstdint>
#include <optional>

#include "osi_environment.pb.h"

namespace vecosim::weather {

/**
 * @enum CloudCover
 * @brief Coarse cloud cover classes the visualization can show.
 *
 * ASAM OSI describes the cloud cover in eights of the sky (oktas), which gives nine levels. The
 * visualization ships three baked sky environments, so the nine levels are grouped into three classes
 * of three levels each, see CloudCoverFromCloudLayer().
 *
 * This enumeration deliberately does not name the sky assets: it lives in the OSI mapping layer,
 * which knows nothing about the renderer. The visualization maps it to the corresponding render::SkyType.
 */
enum class CloudCover : std::uint8_t {
    kClear,         ///< 0/8 to 2/8 of the sky covered.
    kPartlyCloudy,  ///< 3/8 to 5/8 of the sky covered.
    kOvercast       ///< 6/8 to 8/8 of the sky covered, or the sky obscured entirely.
};

/**
 * @struct WeatherConditions
 * @brief Physical description of the weather of one OSI frame, in SI units.
 *
 * This is the anti-corruption layer between the ASAM OSI enumerations, which describe intervals,
 * and the renderer, which needs single numbers. Every enumeration value is mapped to a
 * representative value inside its interval, see RainRateFromPrecipitation() and VisibilityFromFog().
 *
 * A default-constructed instance describes clear, windless weather, which is what a trace without
 * environmental conditions must result in.
 */
struct WeatherConditions {
    double rain_rate_mm_per_hour = 0.0;  ///< Precipitation rate. 0 for no, unknown or other precipitation.

    /// Meteorological optical range of the fog in meters, or std::nullopt for air that is clear
    /// over any distance the visualization can show.
    std::optional<double> fog_visibility_meters;

    double wind_speed_m_per_s = 0.0;         ///< Wind speed. 0 if the trace carries no wind.
    double wind_origin_direction_rad = 0.0;  ///< Direction the wind comes FROM, counterclockwise, 0 pointing north.
    bool has_wind = false;                   ///< True if the trace carried a wind field.

    /// Cloud cover of the frame, or std::nullopt when the trace does not describe it. In that case
    /// the sky selected in the user settings is kept.
    std::optional<CloudCover> cloud_cover;
};

/**
 * @brief Maps an OSI precipitation class to a representative rain rate.
 *
 * The returned value is the geometric mean of the class interval defined by ASAM OSI, which keeps
 * the mapping strictly monotonic across the classes and avoids evaluating the open intervals at
 * their extremes. \c PRECIPITATION_UNKNOWN, \c PRECIPITATION_OTHER and \c PRECIPITATION_NONE map to
 * 0, so no rain is shown for them.
 *
 * @param precipitation The OSI precipitation class.
 * @return The representative rain rate in mm/h.
 */
double RainRateFromPrecipitation(osi3::EnvironmentalConditions_Precipitation precipitation);

/**
 * @brief Maps an OSI fog class to a representative meteorological optical range.
 *
 * The returned value is the geometric mean of the class interval defined by ASAM OSI.
 *
 * \c FOG_UNKNOWN, \c FOG_OTHER and \c FOG_EXCELLENT_VISIBILITY return std::nullopt. The first two
 * carry no information, and the third describes air that is clear over any distance the visualization
 * can show: its 40 km lower bound corresponds to an extinction of about 9.8e-5 1/m, which would
 * still visibly whiten the sky at the 15 km distance the haze assumes for the background.
 *
 * @param fog The OSI fog class.
 * @return The representative visibility in meters, or std::nullopt for clear air.
 */
std::optional<double> VisibilityFromFog(osi3::EnvironmentalConditions_Fog fog);

/**
 * @brief Maps an OSI fractional cloud cover level to one of the three cloud cover classes.
 *
 * The nine okta levels are grouped in equal thirds: 0/8 to 2/8 are clear, 3/8 to 5/8 are partly
 * cloudy and 6/8 to 8/8 are overcast. \c FRACTIONAL_CLOUD_COVER_SKY_OBSCURED describes a sky that
 * cannot be perceived at all, for example in dense fog, and is therefore treated as overcast.
 *
 * \c FRACTIONAL_CLOUD_COVER_UNKNOWN and \c FRACTIONAL_CLOUD_COVER_OTHER return std::nullopt: they
 * carry no information about the sky, so the sky selected in the user settings must be kept.
 *
 * @param fractional_cloud_cover The OSI fractional cloud cover level.
 * @return The cloud cover class, or std::nullopt if the level carries no information.
 */
std::optional<CloudCover> CloudCoverFromCloudLayer(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover fractional_cloud_cover);

/**
 * @brief Extracts the weather of one OSI frame.
 *
 * Absent fields are treated as their neutral value, so environmental conditions that carry no
 * weather yield default-constructed WeatherConditions and therefore no visible effect.
 *
 * @param environmental_conditions The environmental conditions of the frame.
 * @return The physical weather description of the frame.
 */
WeatherConditions WeatherConditionsFromOsi(const osi3::EnvironmentalConditions& environmental_conditions);

}  // namespace vecosim::weather

#endif  // VECOSIM_WEATHER_WEATHER_CONDITIONS_H_
