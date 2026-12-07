// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_OSI_ROTATION_H_
#define VECOSIM_SCENE_OSI_ROTATION_H_

#include <glm/glm.hpp>

namespace vecosim::scene {

/**
 * @brief Rotation of an OSI orientation: yaw about z, then pitch about y, then roll about x (R = Rz * Ry * Rx).
 * @param yaw Yaw in radians.
 * @param pitch Pitch in radians.
 * @param roll Roll in radians.
 * @return The rotation from object to world axes.
 */
glm::mat3 OsiRotationMatrix(float yaw, float pitch, float roll);

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_OSI_ROTATION_H_
