// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shadows/cascaded_shadow_map.h"

#include <cmath>
#include <cstddef>

#include <glm/gtc/matrix_transform.hpp>

namespace vecosim::render {

namespace {

constexpr int kResolutionBase = 4096;

/// Near plane of the light's orthographic projection, in meters.
constexpr float kLightNearPlane = 0.1F;

/// Above this vertical component the light looks almost straight down and world up is no longer a usable up vector.
constexpr float kSteepLight = 0.9F;

/// Light view whose up vector is never parallel to the viewing direction. The world is z up (OSI frame).
glm::mat4 LightView(const glm::vec3& eye, const glm::vec3& center, const glm::vec3& light_direction) {
    const glm::vec3 up = std::abs(light_direction.z) < kSteepLight ? glm::vec3(0.0F, 0.0F, 1.0F) : glm::vec3(1.0F, 0.0F, 0.0F);
    return glm::lookAt(eye, center, up);
}

}  // namespace

CascadeSettings CascadeSettingsFor(const ShadowQuality quality) {
    // The nearest split of the highest tier matches the camera near plane of trace scenes (0.5 m): a cascade that ends
    // at or before the near plane can never be selected, since the shader picks a cascade by view depth.
    constexpr float kUltraNearestSplit = 0.5F;
    switch (quality) {
        case ShadowQuality::kOff:
            return {};
        case ShadowQuality::kLow:
            return {3, {0.05F, 100.0F, 800.0F, kShadowMaxDistance}, kResolutionBase / 2};
        case ShadowQuality::kMedium:
            return {4, {0.05F, 50.0F, 500.0F, 800.0F, kShadowMaxDistance}, kResolutionBase};
        case ShadowQuality::kHigh:
            return {5, {0.05F, 30.0F, 50.0F, 150.0F, 800.0F, kShadowMaxDistance}, kResolutionBase * 2};
        case ShadowQuality::kUltra:
            return {5, {kUltraNearestSplit, 30.0F, 60.0F, 150.0F, 800.0F, kShadowMaxDistance}, kResolutionBase * 3};
    }
    return {};
}

ShadowFrustum ComputeShadowFrustum(const glm::mat4& view_matrix, const glm::mat4& projection_matrix) {
    constexpr std::array<glm::vec4, 8> kNdcCorners {
        glm::vec4(-1.0F, -1.0F, -1.0F, 1.0F), glm::vec4(1.0F, -1.0F, -1.0F, 1.0F), glm::vec4(1.0F, 1.0F, -1.0F, 1.0F), glm::vec4(-1.0F, 1.0F, -1.0F, 1.0F),
        glm::vec4(-1.0F, -1.0F, 1.0F, 1.0F),  glm::vec4(1.0F, -1.0F, 1.0F, 1.0F),  glm::vec4(1.0F, 1.0F, 1.0F, 1.0F),  glm::vec4(-1.0F, 1.0F, 1.0F, 1.0F),
    };
    const glm::mat4 inverse_view_projection = glm::inverse(projection_matrix * view_matrix);
    ShadowFrustum frustum;
    for (std::size_t i = 0; i < kNdcCorners.size(); ++i) {
        const glm::vec4 world_corner = inverse_view_projection * kNdcCorners.at(i);
        frustum.corners.at(i) = glm::vec3(world_corner) / world_corner.w;
        frustum.center += frustum.corners.at(i);
    }
    frustum.center /= static_cast<float>(kNdcCorners.size());
    return frustum;
}

glm::mat4 PerspectiveWithDepthRange(const glm::mat4& projection, const float near_plane, const float far_plane) {
    glm::mat4 result = projection;
    result[2][2] = -(far_plane + near_plane) / (far_plane - near_plane);
    result[3][2] = -(2.0F * far_plane * near_plane) / (far_plane - near_plane);
    return result;
}

std::vector<glm::mat4> CalculateLightSpaceMatrices(const CascadeSettings& settings, const glm::mat4& view_matrix, const glm::mat4& projection_matrix,
                                                   const glm::vec3& light_direction) {
    std::vector<glm::mat4> matrices;
    if (settings.cascade_count <= 0 || settings.cascade_splits.size() < static_cast<std::size_t>(settings.cascade_count) + 1 || settings.resolution <= 0) {
        return matrices;
    }
    const auto resolution = static_cast<float>(settings.resolution);
    matrices.reserve(static_cast<std::size_t>(settings.cascade_count));
    for (int cascade = 0; cascade < settings.cascade_count; ++cascade) {
        const float near_plane = settings.cascade_splits.at(static_cast<std::size_t>(cascade));
        const float far_plane = settings.cascade_splits.at(static_cast<std::size_t>(cascade) + 1);
        const ShadowFrustum frustum = ComputeShadowFrustum(view_matrix, PerspectiveWithDepthRange(projection_matrix, near_plane, far_plane));

        float radius = 0.0F;
        for (const auto& corner : frustum.corners) {
            radius = glm::max(radius, glm::length(corner - frustum.center));
        }
        radius = std::ceil(radius);

        const glm::mat4 light_view = LightView(frustum.center + light_direction * radius, frustum.center, light_direction);
        glm::mat4 light_projection = glm::ortho(-radius, radius, -radius, radius, kLightNearPlane, radius * 2.0F);

        // Snap the projection to whole texels, measured at the world origin, so that the shadows do not shimmer.
        glm::vec4 shadow_origin = light_projection * light_view * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);
        shadow_origin = shadow_origin * resolution / 2.0F;
        glm::vec4 round_offset = (glm::round(shadow_origin) - shadow_origin) * 2.0F / resolution;
        round_offset.z = 0.0F;
        round_offset.w = 0.0F;
        light_projection[3] += round_offset;

        matrices.push_back(light_projection * light_view);
    }
    return matrices;
}

}  // namespace vecosim::render
