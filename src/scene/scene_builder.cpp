// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/scene_builder.h"

#include <algorithm>

namespace vecosim::scene {

namespace {

glm::vec3 Position(const osi3::Vector3d& position) { return {static_cast<float>(position.x()), static_cast<float>(position.y()), static_cast<float>(position.z())}; }

glm::vec3 Size(const osi3::Dimension3d& dimension) {
    return {std::max(static_cast<float>(dimension.length()), kMinimumBoxEdge), std::max(static_cast<float>(dimension.width()), kMinimumBoxEdge),
            std::max(static_cast<float>(dimension.height()), kMinimumBoxEdge)};
}

void Extend(std::optional<Bounds>& bounds, const glm::vec3& position, const glm::vec3& size) {
    // Conservative half extent that covers any orientation of the object.
    const glm::vec3 half_extent(glm::length(size) * 0.5F);
    const Bounds box {position - half_extent, position + half_extent};
    if (!bounds) {
        bounds = box;
        return;
    }
    bounds->min = glm::min(bounds->min, box.min);
    bounds->max = glm::max(bounds->max, box.max);
}

}  // namespace

std::optional<Bounds> ObjectBounds(const osi3::GroundTruth& ground_truth) {
    std::optional<Bounds> bounds;
    for (const auto& object : ground_truth.moving_object()) {
        Extend(bounds, Position(object.base().position()), Size(object.base().dimension()));
    }
    for (const auto& object : ground_truth.stationary_object()) {
        Extend(bounds, Position(object.base().position()), Size(object.base().dimension()));
    }
    return bounds;
}

}  // namespace vecosim::scene
