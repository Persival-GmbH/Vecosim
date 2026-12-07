// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/default_camera.h"

#include <algorithm>
#include <cmath>

#include "scene/camera_controller.h"

namespace vecosim::scene {

namespace {

/// @name Default camera offset per object dimension
/// @{
constexpr float kBehindPerLength = -2.0F;
constexpr float kLeftPerWidth = 2.0F;
constexpr float kAbovePerHeight = 2.5F;
/// @}

/// Edge length that replaces a missing dimension, in meters.
constexpr float kMissingDimension = 1.0F;
/// Offsets shorter than this cannot be scaled reliably (e.g. dimensions below float precision), in meters.
constexpr float kMinimumScalableOffset = 1e-6F;

/// @name Fitting a box
/// @{
constexpr float kFitMargin = 1.5F;
constexpr float kMinimumFitRadius = 0.1F;

/// @}

float DimensionOrDefault(const float value) { return std::isfinite(value) && value > 0.0F ? value : kMissingDimension; }

}  // namespace

glm::vec3 DefaultCameraOffset(const glm::vec3& dimension) {
    glm::vec3 offset(kBehindPerLength * DimensionOrDefault(dimension.x), kLeftPerWidth * DimensionOrDefault(dimension.y), kAbovePerHeight * DimensionOrDefault(dimension.z));
    float distance = glm::length(offset);
    if (!(distance > kMinimumScalableOffset)) {
        offset = glm::vec3(kBehindPerLength, kLeftPerWidth, kAbovePerHeight) * kMissingDimension;
        distance = glm::length(offset);
    }
    if (distance < kMinimumDefaultCameraDistance) {
        return offset * (kMinimumDefaultCameraDistance / distance);
    }
    return offset;
}

Camera DefaultObjectCamera(const TargetPose& target) { return {target.position + (target.rotation * DefaultCameraOffset(target.dimension)), target.position, kWorldUp}; }

Camera FitBoundsCamera(const Bounds& bounds) {
    // Behind-right of the center, looking down.
    const glm::vec3 eye_direction = glm::normalize(glm::vec3(-1.0F, -1.0F, 0.6F));
    const glm::vec3 center = (bounds.min + bounds.max) * 0.5F;
    const float radius = std::max(glm::length(bounds.max - bounds.min) * 0.5F, kMinimumFitRadius);
    const float distance = kFitMargin * radius / std::tan(glm::radians(kFieldOfViewDegrees) * 0.5F);
    return {center + (eye_direction * distance), center, kWorldUp};
}

}  // namespace vecosim::scene
