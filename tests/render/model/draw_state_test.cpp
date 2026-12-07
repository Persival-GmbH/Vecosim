// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/draw_state.h"

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "render/model/coordinate_frames.h"

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-5F;

TEST(RenderDrawStateTest, RegularTransformKeepsCounterClockwiseFrontFaces) {
    const glm::mat4 matrix = glm::scale(glm::rotate(glm::mat4(1.0F), 0.4F, {0.0F, 0.0F, 1.0F}), {2.0F, 3.0F, 4.0F});
    EXPECT_EQ(FrontFaceFor(matrix), static_cast<GLenum>(GL_CCW));
}

TEST(RenderDrawStateTest, MirroringTransformFlipsTheFrontFaces) {
    const glm::mat4 matrix = glm::scale(glm::mat4(1.0F), {-1.0F, 1.0F, 1.0F});
    EXPECT_EQ(FrontFaceFor(matrix), static_cast<GLenum>(GL_CW));
}

TEST(RenderDrawStateTest, GltfToOsiConversionKeepsTheWinding) { EXPECT_EQ(FrontFaceFor(GltfToOsiMatrix()), static_cast<GLenum>(GL_CCW)); }

TEST(RenderDrawStateTest, NormalMatrixKeepsNormalsPerpendicularUnderNonUniformScale) {
    const glm::mat4 model_matrix = glm::scale(glm::mat4(1.0F), {4.0F, 1.0F, 1.0F});
    // A plane through the origin with normal (1, 1, 0) contains the tangent (1, -1, 0).
    const glm::vec3 tangent = glm::vec3(model_matrix * glm::vec4(1.0F, -1.0F, 0.0F, 0.0F));
    const glm::vec3 normal = NormalMatrix(model_matrix) * glm::vec3(1.0F, 1.0F, 0.0F);

    EXPECT_NEAR(glm::dot(tangent, normal), 0.0F, kTolerance);
}

TEST(RenderDrawStateTest, NormalMatrixOfARotationIsTheRotation) {
    const glm::mat4 rotation = glm::rotate(glm::mat4(1.0F), 0.7F, glm::normalize(glm::vec3(1.0F, 2.0F, 3.0F)));
    const glm::mat3 normal_matrix = NormalMatrix(rotation);
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            EXPECT_NEAR(normal_matrix[column][row], rotation[column][row], kTolerance);
        }
    }
}

}  // namespace
}  // namespace vecosim::render
