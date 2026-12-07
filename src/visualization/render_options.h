// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_RENDER_OPTIONS_H_
#define VECOSIM_VISUALIZATION_RENDER_OPTIONS_H_

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "scene/scene_style.h"

namespace vecosim::visualization {

/// Sky used for image-based lighting and as background.
enum class Sky : std::uint8_t {
    kClear,            ///< Clear sky.
    kPartiallyCloudy,  ///< Partially cloudy sky.
    kFullyClouded      ///< Overcast sky.
};

/// Quality of the cascaded shadow maps.
enum class ShadowQuality : std::uint8_t {
    kOff,     ///< No shadows.
    kLow,     ///< Few cascades, low resolution.
    kMedium,  ///< Medium.
    kHigh,    ///< High.
    kUltra    ///< Most cascades, highest resolution.
};

/**
 * @brief Visualization settings of the settings window: light color and intensity, background, sky,
 * anti-aliasing and shadows.
 *
 * OpenGL-free, so the Qt layer can use it.
 */
struct RenderOptions {
    static constexpr float kMinimumLightIntensity = 0.0F;    ///< Lower bound of light_intensity.
    static constexpr float kMaximumLightIntensity = 100.0F;  ///< Upper bound of light_intensity.

    glm::vec3 light_color {1.0F};                                 ///< Display color of the direct light (RGB, 0 to 1).
    float light_intensity = 5.0F;                                 ///< Factor the light color is multiplied by.
    glm::vec3 background_color {scene::SceneStyle::kBackground};  ///< Display color of the background without sky (RGB, 0 to 1).
    Sky sky = Sky::kClear;                                        ///< Sky used for lighting and background.
    int anti_aliasing_samples = 8;                                ///< MSAA samples per pixel; 0 turns anti-aliasing off.
    ShadowQuality shadows = ShadowQuality::kLow;                  ///< Shadow quality.

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const RenderOptions& other) const {
        return light_color == other.light_color && light_intensity == other.light_intensity && background_color == other.background_color && sky == other.sky &&
               anti_aliasing_samples == other.anti_aliasing_samples && shadows == other.shadows;
    }
};

/**
 * @brief The anti-aliasing sample counts that can be chosen: 0 ("Off") and the powers of two from 2 up to the limit.
 * @param max_samples Most samples per pixel the GPU supports; below 2 only "Off" is offered.
 * @return The sample counts in ascending order, starting with 0.
 */
std::vector<int> AntiAliasingLevels(int max_samples);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_RENDER_OPTIONS_H_
