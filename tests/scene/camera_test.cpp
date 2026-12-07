// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera.h"

#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-5F;
const glm::vec3 kUp {0.0F, 0.0F, 1.0F};
constexpr float kRotationTolerance = 1e-3F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

TEST(CameraTest, OrthogonalizesUpVector) {
    const Camera camera({-10.0F, 0.0F, 10.0F}, {0.0F, 0.0F, 0.0F}, kUp);

    EXPECT_NEAR(glm::dot(camera.Up(), camera.Front()), 0.0F, kTolerance);
    EXPECT_GT(camera.Up().z, 0.0F);
}

TEST(CameraTest, LeftPointsToPositiveYWhenLookingAlongX) {
    const Camera camera({-10.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, kUp);

    ExpectNear(camera.Front(), {1.0F, 0.0F, 0.0F});
    ExpectNear(camera.Left(), {0.0F, 1.0F, 0.0F});
}

TEST(CameraTest, MoveLocalTranslatesEyeAndCenter) {
    Camera camera({-10.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, kUp);

    camera.MoveLocal(1.0F, 2.0F, 3.0F);

    ExpectNear(camera.Center(), {3.0F, 1.0F, 2.0F});
    ExpectNear(camera.Eye(), {-7.0F, 1.0F, 2.0F});
}

TEST(CameraTest, FallsBackForDegenerateInput) {
    const Camera same_position({1.0F, 1.0F, 1.0F}, {1.0F, 1.0F, 1.0F}, kUp);
    const Camera looking_straight_down({0.0F, 0.0F, 10.0F}, {0.0F, 0.0F, 0.0F}, kUp);

    ExpectNear(same_position.Center(), {0.0F, 0.0F, 0.0F});
    EXPECT_GT(glm::length(same_position.Eye()), 0.0F);
    EXPECT_FALSE(glm::any(glm::isnan(looking_straight_down.ViewMatrix()[0])));
}

TEST(CameraTest, ViewMatrixMapsCenterOntoNegativeZAxis) {
    const Camera camera({-10.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, kUp);

    const glm::vec4 center_in_view = camera.ViewMatrix() * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);

    EXPECT_NEAR(center_in_view.x, 0.0F, kTolerance);
    EXPECT_NEAR(center_in_view.y, 0.0F, kTolerance);
    EXPECT_NEAR(center_in_view.z, -10.0F, kTolerance);
}

// The rotation tests are ported regression tests. Their camera looks along +y (to the left in the OSI world frame).
Camera LookingLeft() { return {glm::vec3(0.0F), {0.0F, 1.0F, 0.0F}, kUp}; }

glm::vec3 Rotated(const glm::mat4& rotation, const glm::vec3& vector) { return glm::normalize(glm::vec3(rotation * glm::vec4(vector, 0.0F))); }

void ExpectNearRotation(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kRotationTolerance);
    EXPECT_NEAR(actual.y, expected.y, kRotationTolerance);
    EXPECT_NEAR(actual.z, expected.z, kRotationTolerance);
}

TEST(CameraTest, RotateLocalRollsTiltsAndPansInCameraSpace) {
    Camera camera = LookingLeft();
    const glm::vec3 front = camera.Front();
    const glm::vec3 left = camera.Left();
    const glm::vec3 up = camera.Up();
    const float angle = glm::radians(30.0F);
    glm::mat4 rotation = glm::rotate(glm::mat4(1.0F), angle, front);
    rotation = glm::rotate(rotation, angle, left);
    rotation = glm::rotate(rotation, angle, up);

    camera.RotateLocal(angle, angle, angle);

    ExpectNearRotation(camera.Front(), Rotated(rotation, front));
    ExpectNearRotation(camera.Left(), Rotated(rotation, left));
    ExpectNearRotation(camera.Up(), Rotated(rotation, up));
    ExpectNear(camera.Eye(), glm::vec3(0.0F));
}

TEST(CameraTest, RotateLocalWithPositiveTiltLooksDown) {
    Camera camera = LookingLeft();

    camera.RotateLocal(0.0F, 0.1F, 0.0F);

    EXPECT_LT(camera.Front().z, 0.0F);
    EXPECT_GT(camera.Up().z, 0.0F);
}

TEST(CameraTest, RotateWorldTurnsViewAndUpAroundTheAxis) {
    Camera camera = LookingLeft();
    const glm::vec3 front = camera.Front();
    const glm::vec3 left = camera.Left();
    const glm::vec3 up = camera.Up();
    const float angle = glm::radians(30.0F);
    const glm::vec3 axis(0.5F, 0.5F, 0.5F);
    const glm::mat4 rotation = glm::rotate(glm::mat4(1.0F), angle, axis);

    camera.RotateWorld(angle, axis);

    ExpectNearRotation(camera.Front(), Rotated(rotation, front));
    ExpectNearRotation(camera.Left(), Rotated(rotation, left));
    ExpectNearRotation(camera.Up(), Rotated(rotation, up));
    ExpectNear(camera.Eye(), glm::vec3(0.0F));
}

TEST(CameraTest, RotateWorldAroundUpWithPositiveAngleLooksLeft) {
    Camera camera({0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, kUp);

    camera.RotateWorld(0.1F, kUp);

    EXPECT_GT(camera.Front().y, 0.0F);
}

TEST(CameraTest, HasNoNanWithUpAlongTheViewDirection) {
    const Camera camera(glm::vec3(0.0F), {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F});

    EXPECT_FALSE(glm::any(glm::isnan(camera.Eye())));
    EXPECT_FALSE(glm::any(glm::isnan(camera.Center())));
    EXPECT_FALSE(glm::any(glm::isnan(camera.Up())));
}

TEST(CameraTest, DistanceIsTheLengthFromEyeToCenter) { EXPECT_NEAR(Camera({-3.0F, 0.0F, 4.0F}, glm::vec3(0.0F), kUp).Distance(), 5.0F, kTolerance); }

TEST(CameraTest, ProjectionCoversCloseAndFarPoints) {
    const Camera camera({-10.0F, 0.0F, 0.0F}, glm::vec3(0.0F), kUp);
    const glm::mat4 clip_from_world = ProjectionMatrix(camera, 1.5F) * camera.ViewMatrix();

    for (const float x : {-9.85F, 0.0F, 14000.0F}) {
        const glm::vec4 clip = clip_from_world * glm::vec4(x, 0.0F, 0.0F, 1.0F);
        EXPECT_GT(clip.w, 0.0F) << x;
        EXPECT_LT(std::abs(clip.z / clip.w), 1.0F) << x;
    }
}

TEST(CameraTest, ProjectionCoversTheCenterOfAFarCamera) {
    const Camera camera({-3000.0F, 0.0F, 2000.0F}, glm::vec3(0.0F), kUp);

    const glm::vec4 clip = ProjectionMatrix(camera, 1.5F) * camera.ViewMatrix() * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);

    EXPECT_GT(clip.w, 0.0F);
    EXPECT_LT(std::abs(clip.z / clip.w), 1.0F);
}

TEST(CameraTest, FallsBackForNonFiniteInput) {
    const float nan = std::nanf("");
    for (const Camera& camera : {Camera({nan, 0.0F, 0.0F}, glm::vec3(0.0F), kUp), Camera({-1.0F, 0.0F, 0.0F}, {INFINITY, 0.0F, 0.0F}, kUp),
                                 Camera({-1.0F, 0.0F, 0.0F}, glm::vec3(0.0F), {0.0F, nan, 1.0F})}) {
        EXPECT_TRUE(IsFinite(camera.Eye()));
        EXPECT_TRUE(IsFinite(camera.Center()));
        EXPECT_TRUE(IsFinite(camera.Up()));
    }
}

}  // namespace
}  // namespace vecosim::scene
