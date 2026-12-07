// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/osi_rotation.h"

#include <cmath>

namespace vecosim::scene {

glm::mat3 OsiRotationMatrix(const float yaw, const float pitch, const float roll) {
    const float cos_yaw = std::cos(yaw);
    const float sin_yaw = std::sin(yaw);
    const float cos_pitch = std::cos(pitch);
    const float sin_pitch = std::sin(pitch);
    const float cos_roll = std::cos(roll);
    const float sin_roll = std::sin(roll);
    // Column-major Rz(yaw) * Ry(pitch) * Rx(roll).
    return {glm::vec3(cos_pitch * cos_yaw, cos_pitch * sin_yaw, -sin_pitch),                                                                             // first column
            glm::vec3(sin_roll * sin_pitch * cos_yaw - cos_roll * sin_yaw, sin_roll * sin_pitch * sin_yaw + cos_roll * cos_yaw, sin_roll * cos_pitch),   // second
            glm::vec3(cos_roll * sin_pitch * cos_yaw + sin_roll * sin_yaw, cos_roll * sin_pitch * sin_yaw - sin_roll * cos_yaw, cos_roll * cos_pitch)};  // third
}

}  // namespace vecosim::scene
