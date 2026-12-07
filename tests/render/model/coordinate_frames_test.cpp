// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/coordinate_frames.h"

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-5F;
constexpr float kHalfPi = 1.5707963F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

glm::vec3 TransformPoint(const glm::mat4& matrix, const glm::vec3& point) { return {matrix * glm::vec4(point, 1.0F)}; }

TEST(RenderCoordinateFramesTest, GltfUpBecomesOsiUp) { ExpectNear(TransformPoint(GltfToOsiMatrix(), {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, 1.0F}); }

TEST(RenderCoordinateFramesTest, GltfForwardStaysOsiForward) { ExpectNear(TransformPoint(GltfToOsiMatrix(), {1.0F, 0.0F, 0.0F}), {1.0F, 0.0F, 0.0F}); }

TEST(RenderCoordinateFramesTest, GltfRightBecomesOsiRight) {
    // OSI y points left, so the model's right side (+z) maps to -y.
    ExpectNear(TransformPoint(GltfToOsiMatrix(), {0.0F, 0.0F, 1.0F}), {0.0F, -1.0F, 0.0F});
}

TEST(RenderCoordinateFramesTest, ConversionIsAProperRotation) {
    const glm::mat4 conversion = GltfToOsiMatrix();
    EXPECT_NEAR(glm::determinant(conversion), 1.0F, kTolerance) << "must keep handedness and winding order";
    const glm::mat3 rotation(conversion);
    const glm::mat3 identity = glm::transpose(rotation) * rotation;
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            EXPECT_NEAR(identity[column][row], column == row ? 1.0F : 0.0F, kTolerance);
        }
    }
}

TEST(RenderCoordinateFramesTest, VectorConversionsAreInverse) {
    const glm::vec3 osi {1.0F, 2.0F, 3.0F};
    ExpectNear(OsiToGltf(osi), {1.0F, 3.0F, -2.0F});
    ExpectNear(GltfToOsi(OsiToGltf(osi)), osi);
    ExpectNear(GltfToOsi({4.0F, 5.0F, 6.0F}), TransformPoint(GltfToOsiMatrix(), {4.0F, 5.0F, 6.0F}));
}

TEST(RenderCoordinateFramesTest, ModelOfAnUnrotatedObjectIsUprightAndFacesForward) {
    ObjectPose pose;
    pose.position = {10.0F, 20.0F, 1.0F};
    const glm::mat4 model_matrix = GltfObjectModelMatrix(pose);

    ExpectNear(TransformPoint(model_matrix, {0.0F, 0.0F, 0.0F}), pose.position);
    ExpectNear(TransformPoint(model_matrix, {2.0F, 0.0F, 0.0F}), {12.0F, 20.0F, 1.0F});  // front of the model
    ExpectNear(TransformPoint(model_matrix, {0.0F, 1.5F, 0.0F}), {10.0F, 20.0F, 2.5F});  // roof of the model
}

TEST(RenderCoordinateFramesTest, YawTurnsTheModelAroundTheWorldUpAxis) {
    ObjectPose pose;
    pose.yaw = kHalfPi;
    const glm::mat4 model_matrix = GltfObjectModelMatrix(pose);

    ExpectNear(TransformPoint(model_matrix, {1.0F, 0.0F, 0.0F}), {0.0F, 1.0F, 0.0F});  // front now points left
    ExpectNear(TransformPoint(model_matrix, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, 1.0F});  // still upright
}

TEST(RenderCoordinateFramesTest, ScaleIsAppliedInTheModelFrame) {
    const glm::mat4 model_matrix = GltfObjectModelMatrix(ObjectPose(), GltfScaleForDimension(4.0F, 2.0F, 1.5F));

    ExpectNear(TransformPoint(model_matrix, {0.5F, 0.0F, 0.0F}), {2.0F, 0.0F, 0.0F});   // half length
    ExpectNear(TransformPoint(model_matrix, {0.0F, 0.0F, -0.5F}), {0.0F, 1.0F, 0.0F});  // half width, to the left
    ExpectNear(TransformPoint(model_matrix, {0.0F, 0.5F, 0.0F}), {0.0F, 0.0F, 0.75F});  // half height
}

TEST(RenderCoordinateFramesTest, GroundOriginIsMovedDownByHalfTheHeight) {
    ObjectPose pose;
    pose.position = {0.0F, 0.0F, 0.75F};  // bounding box center of an object 1.5 m high standing on the ground
    const glm::mat4 model_matrix = GltfObjectModelMatrix(pose, glm::vec3(1.0F), 1.5F);

    ExpectNear(TransformPoint(model_matrix, {0.0F, 0.0F, 0.0F}), {0.0F, 0.0F, 0.0F});
}

TEST(RenderCoordinateFramesTest, GroundOriginFollowsThePitchedUpAxis) {
    ObjectPose pose;
    pose.pitch = kHalfPi;  // object up axis now points along world +x... rotated: R * (0, 0, 1) = (1, 0, 0)
    const glm::mat4 model_matrix = GltfObjectModelMatrix(pose, glm::vec3(1.0F), 2.0F);

    ExpectNear(TransformPoint(model_matrix, {0.0F, 0.0F, 0.0F}), {-1.0F, 0.0F, 0.0F});
}

TEST(RenderCoordinateFramesTest, ScaleForDimensionReordersToTheModelAxes) { ExpectNear(GltfScaleForDimension(4.0F, 2.0F, 1.5F), {4.0F, 1.5F, 2.0F}); }

}  // namespace
}  // namespace vecosim::render
