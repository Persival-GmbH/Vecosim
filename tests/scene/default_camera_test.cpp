// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/default_camera.h"

#include <cmath>

#include <gtest/gtest.h>

#include "scene/osi_rotation.h"

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-3F;
constexpr float kHalfPi = 1.5707963F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

TargetPose Target(const glm::vec3& position, const glm::vec3& dimension, const float yaw) { return TargetPose {position, OsiRotationMatrix(yaw, 0.0F, 0.0F), dimension}; }

// The expected values of these ported regression tests were converted from the former y-up frame: a point (x, y, z)
// there is (x, -z, y) in the OSI world frame.

TEST(DefaultCameraTest, ViewOfAnObjectIsBehindLeftOfAndAboveIt) {
    const Camera camera = DefaultObjectCamera(Target({10.0F, 5.0F, 0.0F}, {4.0F, 2.0F, 1.5F}, 0.0F));

    ExpectNear(camera.Eye(), {2.0F, 9.0F, 3.75F});  // formerly (2, 3.75, -9)
    ExpectNear(camera.Center(), {10.0F, 5.0F, 0.0F});
}

TEST(DefaultCameraTest, ViewTurnsWithTheObject) {
    const Camera camera = DefaultObjectCamera(Target(glm::vec3(0.0F), {4.0F, 2.0F, 1.5F}, kHalfPi));

    ExpectNear(camera.Eye(), {-4.0F, -8.0F, 3.75F});  // formerly (-4, 3.75, 8)
    ExpectNear(camera.Center(), glm::vec3(0.0F));
}

TEST(DefaultCameraTest, ZeroDimensionsCountAsOneMeterAndKeepTheMinimumDistance) {
    const Camera camera = DefaultObjectCamera(Target({5.0F, 5.0F, 5.0F}, glm::vec3(0.0F), 0.0F));

    const glm::vec3 expected_offset = glm::normalize(glm::vec3(-2.0F, 2.0F, 2.5F)) * kMinimumDefaultCameraDistance;  // formerly (-2, 2.5, -2)
    ExpectNear(camera.Eye(), glm::vec3(5.0F) + expected_offset);
    ExpectNear(camera.Center(), glm::vec3(5.0F));
}

TEST(DefaultCameraTest, OffsetScalesWithALargeObject) {
    // Dimensions of the host vehicle in the example trace file.
    const glm::vec3 offset = DefaultCameraOffset({3.85F, 1.62F, 1.30F});

    ExpectNear(offset, {-7.7F, 3.24F, 3.25F});  // formerly (-7.7, 3.25, -3.24)
    EXPECT_GT(glm::length(offset), kMinimumDefaultCameraDistance);
}

TEST(DefaultCameraTest, OffsetIsLengthenedToTheMinimumDistanceForASmallObject) {
    const glm::vec3 offset = DefaultCameraOffset({0.1F, 0.1F, 0.1F});

    EXPECT_NEAR(glm::length(offset), kMinimumDefaultCameraDistance, kTolerance);
    ExpectNear(glm::normalize(offset), glm::normalize(glm::vec3(-0.2F, 0.2F, 0.25F)));  // same direction as unclamped
}

TEST(DefaultCameraTest, OffsetIsFiniteForDimensionsBelowFloatPrecision) {
    for (const float tiny : {1e-40F, 1e-30F}) {
        const glm::vec3 offset = DefaultCameraOffset(glm::vec3(tiny));

        EXPECT_NEAR(glm::length(offset), kMinimumDefaultCameraDistance, kTolerance) << tiny;
    }
}

TEST(DefaultCameraTest, InvalidDimensionsCountAsOneMeter) {
    const glm::vec3 offset = DefaultCameraOffset({std::nanf(""), -3.0F, INFINITY});

    ExpectNear(offset, DefaultCameraOffset(glm::vec3(1.0F)));
}

TEST(DefaultCameraTest, ViewOfASmallRotatedObjectKeepsTheMinimumDistance) {
    const Camera camera = DefaultObjectCamera(Target({1.0F, 2.0F, 0.0F}, glm::vec3(0.1F), kHalfPi));

    EXPECT_NEAR(camera.Distance(), kMinimumDefaultCameraDistance, kTolerance);
}

TEST(DefaultCameraTest, FitBoundsTargetsTheCenterOfTheBox) {
    const Camera camera = FitBoundsCamera(Bounds {{100.0F, 0.0F, 0.0F}, {120.0F, 10.0F, 2.0F}});

    ExpectNear(camera.Center(), {110.0F, 5.0F, 1.0F});
    EXPECT_GT(camera.Distance(), 10.0F);
    EXPECT_GT(camera.Eye().z, camera.Center().z);
}

}  // namespace
}  // namespace vecosim::scene
