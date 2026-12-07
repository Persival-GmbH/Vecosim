// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/frame_policy.h"

#include <algorithm>
#include <cstdint>

#include "scene/scene_style.h"

namespace vecosim::render {

namespace {

constexpr int kPreferredMaximumSamples = 8;
constexpr float kGamma = 2.2F;

/// The extent of a fresh allocation: rounded up to the granularity, limited to the maximum unless the request exceeds it.
int AllocationExtent(const int requested, const int max_size) {
    const int rounded = ((requested + kRenderTargetGranularity - 1) / kRenderTargetGranularity) * kRenderTargetGranularity;
    return std::max(requested, std::min(rounded, max_size));
}

std::int64_t PixelCount(const PixelSize& size) { return static_cast<std::int64_t>(size.width) * size.height; }

}  // namespace

PixelSize RenderTargetAllocation(const std::optional<PixelSize>& allocated, const PixelSize& requested, const int max_size) {
    const PixelSize fresh {AllocationExtent(requested.width, max_size), AllocationExtent(requested.height, max_size)};
    if (!allocated) {
        return fresh;
    }
    const bool fits = requested.width <= allocated->width && requested.height <= allocated->height;
    const bool much_larger = PixelCount(*allocated) > kRenderTargetShrinkFactor * PixelCount(fresh);
    return fits && !much_larger ? *allocated : fresh;
}

int ClampSampleCount(const int requested, const SampleLimits& limits) {
    if (requested <= 1) {
        return 1;
    }
    const int supported = std::max(1, std::min(limits.max_color_texture_samples, limits.max_depth_texture_samples));
    if (requested <= supported) {
        return requested;
    }
    return kPreferredMaximumSamples <= supported ? kPreferredMaximumSamples : supported;
}

glm::vec4 SolidPassClearColor(const bool show_sky, const glm::vec4& background) {
    if (show_sky) {
        return {0.0F, 0.0F, 0.0F, 1.0F};
    }
    return DisplayToLinear(background);
}

bool ToneMappingEnabled(const bool show_sky, const bool is_ambient, const bool false_color_enabled) { return show_sky && !is_ambient && !false_color_enabled; }

bool WeatherEffectsEnabled(const bool show_environmental_effects, const bool false_color_enabled, const bool has_osi_content) {
    return show_environmental_effects && !false_color_enabled && has_osi_content;
}

glm::vec3 HazeColor(const bool show_sky, const glm::vec4& background) { return show_sky ? scene::SceneStyle::kSkyHaze : glm::vec3(SolidPassClearColor(false, background)); }

bool ShadowPassEnabled(const ShadowQuality quality, const bool light_from_camera, const bool is_ambient, const bool false_color_enabled) {
    return quality != ShadowQuality::kOff && !light_from_camera && !is_ambient && !false_color_enabled;
}

bool InstancingEnabled(const bool false_color_enabled) { return !false_color_enabled; }

bool TransparencyPassEnabled(const bool false_color_enabled) { return !false_color_enabled; }

bool TransparencyPassNeeded(const bool false_color_enabled, const bool has_blend_primitives, const bool has_translucent_boxes) {
    return has_translucent_boxes || (has_blend_primitives && TransparencyPassEnabled(false_color_enabled));
}

bool ShadowsReceived(const ShadowQuality quality, const bool light_from_camera) { return quality != ShadowQuality::kOff && !light_from_camera; }

glm::vec4 DisplayToLinear(const glm::vec4& color) { return {glm::pow(glm::vec3(color), glm::vec3(kGamma)), color.a}; }

}  // namespace vecosim::render
