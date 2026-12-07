// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_DEFAULT_CAMERA_H_
#define VECOSIM_SCENE_DEFAULT_CAMERA_H_

#include <glm/glm.hpp>

#include "scene/camera.h"
#include "scene/scene_builder.h"

namespace vecosim::scene {

/**
 * @brief Position, orientation and size of an object the camera can look at, in the OSI world frame.
 */
struct TargetPose {
    glm::vec3 position {0.0F};   ///< Center of the object's bounding box, in meters.
    glm::mat3 rotation {1.0F};   ///< Rotation from object to world axes (see OsiRotationMatrix()).
    glm::vec3 dimension {0.0F};  ///< Length, width and height of the bounding box, in meters.
};

/// The default camera is at least this far from the object it looks at, in meters.
inline constexpr float kMinimumDefaultCameraDistance = 7.0F;

/**
 * @brief Offset of the default camera from an object, in the object frame (x forward, y left, z up): behind, to the
 * left of and above the object, scaled with its size, at (-2 length, 2 width, 2.5 height). Missing (zero) dimensions
 * count as 1 m. For small objects, the offset is lengthened to kMinimumDefaultCameraDistance, keeping its direction.
 * @param dimension Length, width and height of the object.
 * @return The offset.
 */
glm::vec3 DefaultCameraOffset(const glm::vec3& dimension);

/**
 * @brief The default view of an object, e.g. of the host vehicle when a trace is opened or the view is reset: placed
 * at DefaultCameraOffset() in the object frame and looking at the object's center.
 * @param target The object.
 * @return The camera.
 */
Camera DefaultObjectCamera(const TargetPose& target);

/**
 * @brief A view that shows a whole box, e.g. all objects of a scene without a host vehicle: from behind-right and
 * above its center.
 * @param bounds The box.
 * @return The camera.
 */
Camera FitBoundsCamera(const Bounds& bounds);

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_DEFAULT_CAMERA_H_
