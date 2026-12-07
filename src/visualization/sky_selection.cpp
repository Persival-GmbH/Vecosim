// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/sky_selection.h"

namespace vecosim::visualization {

render::SkyType DeriveEffectiveSkyType(const render::SkyType selected_sky_type, const std::optional<weather::CloudCover>& cloud_cover, const bool environmental_effects_enabled) {
    if (!environmental_effects_enabled || !cloud_cover.has_value()) {
        return selected_sky_type;
    }
    switch (*cloud_cover) {
        case weather::CloudCover::kClear:
            return render::SkyType::kClear;
        case weather::CloudCover::kPartlyCloudy:
            return render::SkyType::kPartiallyCloudy;
        case weather::CloudCover::kOvercast:
            return render::SkyType::kFullyClouded;
    }
    return selected_sky_type;
}

}  // namespace vecosim::visualization
