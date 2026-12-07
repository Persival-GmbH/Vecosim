// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/weather/atmospheric_haze.h"

#include <glm/gtc/type_ptr.hpp>

namespace vecosim::render {

AtmosphericHaze HazeOf(const weather::WeatherParameters& parameters, const glm::vec3& display_color, const bool tone_mapping) {
    if (!parameters.haze_enabled) {
        return {};
    }
    return {parameters.extinction_per_meter, parameters.haze_scale_height_meters, display_color, tone_mapping};
}

bool RainVisible(const weather::WeatherParameters& parameters) { return parameters.rain_enabled && parameters.particle_count > 0; }

void SetAtmosphericHazeUniforms(const ProgramUniforms& uniforms, const AtmosphericHaze& haze) {
    glUniform1f(uniforms.haze_extinction_per_meter, haze.extinction_per_meter);
    glUniform1f(uniforms.haze_scale_height_meters, haze.scale_height_meters);
    glUniform3fv(uniforms.haze_display_color, 1, glm::value_ptr(haze.display_color));
    glUniform1i(uniforms.haze_tone_mapping_enabled, haze.tone_mapping ? 1 : 0);
}

}  // namespace vecosim::render
