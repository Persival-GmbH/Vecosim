// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_LIGHTING_LIGHT_SETTINGS_H_
#define VECOSIM_RENDER_LIGHTING_LIGHT_SETTINGS_H_

#include <cstdint>

#include <glm/vec3.hpp>

namespace vecosim::render {

/// Sky environment maps with a baked sun, used for image-based lighting and as background.
enum class SkyType : std::uint8_t {
    kClear,            ///< Clear sky (directory `clear/`).
    kPartiallyCloudy,  ///< Partially cloudy sky (directory `partially_cloudy/`).
    kFullyClouded      ///< Overcast sky (directory `fully_clouded/`).
};

/// Quality of the cascaded shadow maps; see CascadeSettingsFor() for cascade counts and resolutions.
enum class ShadowQuality : std::uint8_t {
    kOff,     ///< No shadows.
    kLow,     ///< 3 cascades of 2048x2048 (about 50 MB of GPU memory).
    kMedium,  ///< 4 cascades of 4096x4096 (about 270 MB).
    kHigh,    ///< 5 cascades of 8192x8192 (about 1.3 GB).
    kUltra    ///< 5 cascades of 12288x12288 (about 3 GB); may not fit on smaller GPUs, which is reported as a warning.
};

/**
 * @brief The directional (sun) light as set by the user.
 *
 * The direction is given by two angles in degrees, as on the elevation and azimuth sliders (both 0 to 180). In the OSI
 * world frame (x forward, y left, z up) the direction toward the light is
 * (sin(azimuth) cos(elevation), cos(azimuth) cos(elevation), sin(elevation)): elevation 0 and 180 lie in the horizontal
 * plane, 90 is straight overhead; azimuth 0 points along +y (left), 90 along +x (forward).
 */
struct SunLightRequest {
    float elevation_degrees = 45.0F;  ///< Elevation of the light above the horizontal plane, in degrees (0 to 180).
    float azimuth_degrees = 0.0F;     ///< Azimuth of the light, measured from the world y axis toward x, in degrees (0 to 180).
    glm::vec3 light_color {1.0F};     ///< Color of the light source.
    float intensity_factor = 5.0F;    ///< Scalar the color is multiplied by.
    bool is_ambient = false;          ///< Ambient scene coloring mode: neutral light, no shadows, no tone mapping.
};

/**
 * @brief The light settings of one frame.
 *
 * The direct light comes from the camera (light_from_camera) or is a directional sun. While a sky is shown, the sun
 * follows the direction baked into that sky, so that highlights and shadows match the visible sky; the elevation and
 * azimuth only apply without a sky.
 */
struct LightSettings {
    bool light_from_camera = false;               ///< "Light from view point" instead of "Directional light"; casts no shadows.
    SunLightRequest sun;                          ///< The directional light.
    bool image_based_lighting = true;             ///< Sky lighting (image-based lighting) and sky background.
    SkyType sky = SkyType::kClear;                ///< The sky used for image-based lighting and as background.
    ShadowQuality shadows = ShadowQuality::kLow;  ///< Shadow quality of the directional light.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_LIGHTING_LIGHT_SETTINGS_H_
