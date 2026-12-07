// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shadows/shadow_budget.h"

#include "render/shadows/cascaded_shadow_map.h"

namespace vecosim::render {

namespace {

constexpr std::int64_t kBytesPerDepthTexel = 4;

/// The next lower quality; Low stays Low.
ShadowQuality LowerQuality(const ShadowQuality quality) {
    switch (quality) {
        case ShadowQuality::kUltra:
            return ShadowQuality::kHigh;
        case ShadowQuality::kHigh:
            return ShadowQuality::kMedium;
        case ShadowQuality::kMedium:
        case ShadowQuality::kLow:
            return ShadowQuality::kLow;
        case ShadowQuality::kOff:
            return ShadowQuality::kOff;
    }
    return ShadowQuality::kLow;
}

bool IsBudgeted(const ShadowQuality quality) { return quality == ShadowQuality::kHigh || quality == ShadowQuality::kUltra; }

}  // namespace

std::int64_t ShadowMapBytes(const ShadowQuality quality) {
    const CascadeSettings settings = CascadeSettingsFor(quality);
    const auto edge = static_cast<std::int64_t>(settings.resolution);
    return edge * edge * kBytesPerDepthTexel * settings.cascade_count;
}

ShadowQuality ShadowQualityWithinBudget(const ShadowQuality requested, const std::optional<std::int64_t> available_bytes) {
    if (!available_bytes || !IsBudgeted(requested)) {
        return requested;
    }
    const auto budget = static_cast<double>(*available_bytes) * kShadowMemoryShare;
    ShadowQuality quality = requested;
    while (quality != ShadowQuality::kLow && static_cast<double>(ShadowMapBytes(quality)) > budget) {
        quality = LowerQuality(quality);
    }
    return quality;
}

std::string ShadowQualityName(const ShadowQuality quality) {
    switch (quality) {
        case ShadowQuality::kOff:
            return "Off";
        case ShadowQuality::kLow:
            return "Low";
        case ShadowQuality::kMedium:
            return "Medium";
        case ShadowQuality::kHigh:
            return "High";
        case ShadowQuality::kUltra:
            return "Ultra";
    }
    return "unknown";
}

}  // namespace vecosim::render
