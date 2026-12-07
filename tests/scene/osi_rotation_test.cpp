// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/osi_rotation.h"

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-5F;

TEST(OsiRotationTest, MatchesYawPitchRollAxisRotations) {
    const float yaw = 0.3F;
    const float pitch = -0.2F;
    const float roll = 0.1F;
    glm::mat4 expected = glm::rotate(glm::mat4(1.0F), yaw, {0.0F, 0.0F, 1.0F});
    expected = glm::rotate(expected, pitch, {0.0F, 1.0F, 0.0F});
    expected = glm::rotate(expected, roll, {1.0F, 0.0F, 0.0F});

    const glm::mat3 rotation = OsiRotationMatrix(yaw, pitch, roll);

    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            EXPECT_NEAR(rotation[column][row], expected[column][row], kTolerance);
        }
    }
}

}  // namespace
}  // namespace vecosim::scene
