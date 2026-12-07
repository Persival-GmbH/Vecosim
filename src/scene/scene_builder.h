// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_SCENE_BUILDER_H_
#define VECOSIM_SCENE_SCENE_BUILDER_H_

#include <optional>

#include "osi_groundtruth.pb.h"
#include <glm/glm.hpp>

namespace vecosim::scene {

/**
 * @brief Axis-aligned bounding box of a scene.
 */
struct Bounds {
    glm::vec3 min {0.0F};  ///< Minimum corner.
    glm::vec3 max {0.0F};  ///< Maximum corner.
};

/// Edge length used for objects without (or with a zero) dimension, in meters.
constexpr float kMinimumBoxEdge = 0.1F;

/**
 * @brief Computes an axis-aligned box containing all objects, e.g. to frame the camera.
 * @param ground_truth The ground truth.
 * @return The bounds, or no value if there are no objects.
 */
std::optional<Bounds> ObjectBounds(const osi3::GroundTruth& ground_truth);

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_SCENE_BUILDER_H_
