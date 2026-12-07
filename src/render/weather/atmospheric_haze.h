// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_WEATHER_ATMOSPHERIC_HAZE_H_
#define VECOSIM_RENDER_WEATHER_ATMOSPHERIC_HAZE_H_

#include <glm/glm.hpp>

#include "render/shader/shader_program.h"
#include "weather/weather_parameters.h"

namespace vecosim::render {

/**
 * @brief The atmospheric haze parameters that scene shaders outside the weather pass need.
 *
 * The full screen haze pass reads the depth buffer of the opaque scene and can therefore only reach surfaces that wrote
 * depth. Transparent geometry never does, so it has to apply the same extinction in its own fragment shader. This
 * struct carries the parameters the two share.
 *
 * A default constructed instance describes clear air: the extinction is 0, which makes the transmittance 1 and leaves
 * the colors unchanged.
 */
struct AtmosphericHaze {
    float extinction_per_meter = 0.0F;  ///< Extinction coefficient at ground level, in 1/m. 0 disables the haze.
    float scale_height_meters = 0.0F;   ///< Height at which the haze density has dropped to 1/e.
    glm::vec3 display_color {0.0F};     ///< Color distant geometry fades into, as it should appear after tone mapping.
    bool tone_mapping = false;          ///< Whether the final screen pass applies tone mapping.
};

/**
 * @brief The haze of a frame.
 *
 * @param parameters The weather render parameters of the frame.
 * @param display_color The color distant geometry fades into (see HazeColor()).
 * @param tone_mapping Whether the final screen pass applies tone mapping.
 * @return The haze, or clear air if the weather calls for no haze.
 */
AtmosphericHaze HazeOf(const weather::WeatherParameters& parameters, const glm::vec3& display_color, bool tone_mapping);

/**
 * @brief Whether the rain pass has anything to draw.
 * @param parameters The weather render parameters of the frame.
 * @return True if the weather calls for rain with at least one streak.
 */
bool RainVisible(const weather::WeatherParameters& parameters);

/**
 * @brief Sets the atmospheric haze uniforms on a program that renders scene geometry.
 *
 * The program must be in use. Programs that do not declare the uniforms are unaffected (their locations are -1), so
 * this may be called for any forward program.
 *
 * @param uniforms The uniform locations of the program.
 * @param haze The haze of the current frame.
 */
void SetAtmosphericHazeUniforms(const ProgramUniforms& uniforms, const AtmosphericHaze& haze);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_WEATHER_ATMOSPHERIC_HAZE_H_
