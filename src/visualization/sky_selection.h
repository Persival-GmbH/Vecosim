// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SKY_SELECTION_H_
#define VECOSIM_VISUALIZATION_SKY_SELECTION_H_

#include <optional>

#include "render/lighting/light_settings.h"
#include "weather/weather_conditions.h"

namespace vecosim::visualization {

/**
 * @brief Decides which sky is actually rendered.
 *
 * The ground truth of a trace may describe the cloud cover, in which case the visualization follows it rather than the
 * sky the user picked in the settings. The user's choice is never overwritten, so it reappears as soon as the ground
 * truth stops describing the cover or the effects are switched off. This mapping lives in the visualization layer
 * rather than in the OSI weather model, which knows nothing about the sky assets.
 *
 * @param selected_sky_type The sky selected by the user in the settings.
 * @param cloud_cover The cloud cover of the current ground truth, or std::nullopt if the trace does not describe it.
 * @param environmental_effects_enabled True if the user enabled the ground truth environmental effects.
 * @return The sky to render, and to derive the baked sun direction and the shadows from.
 */
render::SkyType DeriveEffectiveSkyType(render::SkyType selected_sky_type, const std::optional<weather::CloudCover>& cloud_cover, bool environmental_effects_enabled);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SKY_SELECTION_H_
