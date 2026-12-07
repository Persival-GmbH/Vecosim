// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADOWS_SHADOW_BUDGET_H_
#define VECOSIM_RENDER_SHADOWS_SHADOW_BUDGET_H_

#include <cstdint>
#include <optional>
#include <string>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/// Share of the currently available GPU memory the shadow maps may take.
inline constexpr double kShadowMemoryShare = 0.5;

/**
 * @brief GPU memory the shadow maps of a quality need (32-bit depth per texel, one layer per cascade).
 * @param quality The shadow quality.
 * @return The size in bytes, 0 for ShadowQuality::kOff.
 */
std::int64_t ShadowMapBytes(ShadowQuality quality);

/**
 * @brief The shadow quality to allocate, given the GPU memory that is currently available.
 *
 * Only the large qualities (High and Ultra) are checked: if their shadow maps would take more than kShadowMemoryShare
 * of the available memory, the highest lower quality that fits is used, at least Low. Without information about the
 * available memory (no vendor extension), the requested quality is kept and its allocation may still fail.
 *
 * @param requested The quality selected by the user.
 * @param available_bytes The currently available GPU memory, or no value if unknown.
 * @return The quality to allocate, at most @p requested.
 */
ShadowQuality ShadowQualityWithinBudget(ShadowQuality requested, std::optional<std::int64_t> available_bytes);

/**
 * @param quality A shadow quality.
 * @return Its name as shown to the user, e.g. "Ultra".
 */
std::string ShadowQualityName(ShadowQuality quality);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADOWS_SHADOW_BUDGET_H_
