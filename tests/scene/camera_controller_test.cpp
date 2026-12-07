// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_controller.h"

#include <gtest/gtest.h>

#include "scene/trackball_camera_controller.h"

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-4F;

TEST(CameraControllerTest, EveryModeTurnsWithTheLeftButton) {
    for (const auto mode : {CameraMode::kFirstPerson, CameraMode::kPanAndRotate, CameraMode::kTrackObject}) {
        EXPECT_EQ(DragActionFor(mode, true, false, false, false), DragAction::kTurn);
    }
}

TEST(CameraControllerTest, PanAndRotatePansWithControlOrTheMiddleButtonAndZoomsWithAlt) {
    EXPECT_EQ(DragActionFor(CameraMode::kPanAndRotate, true, false, true, false), DragAction::kPan);
    EXPECT_EQ(DragActionFor(CameraMode::kPanAndRotate, false, true, false, false), DragAction::kPan);
    EXPECT_EQ(DragActionFor(CameraMode::kPanAndRotate, true, false, false, true), DragAction::kZoom);
}

TEST(CameraControllerTest, OtherModesIgnoreTheMiddleButtonAndTurnWithModifiers) {
    for (const auto mode : {CameraMode::kFirstPerson, CameraMode::kTrackObject}) {
        EXPECT_FALSE(DragActionFor(mode, false, true, false, false));
        EXPECT_EQ(DragActionFor(mode, true, false, true, false), DragAction::kTurn);
        EXPECT_EQ(DragActionFor(mode, true, false, false, true), DragAction::kTurn);
    }
}

TEST(CameraControllerTest, NoButtonDoesNothing) { EXPECT_FALSE(DragActionFor(CameraMode::kPanAndRotate, false, false, true, true)); }

TEST(CameraControllerTest, SpeedIsClamped) {
    TrackballCameraController controller(Camera({-10.0F, 0.0F, 0.0F}, glm::vec3(0.0F), kWorldUp), 0.5F);
    EXPECT_FLOAT_EQ(controller.Speed(), 0.5F);

    controller.SetSpeed(50.0F);
    EXPECT_FLOAT_EQ(controller.Speed(), kMaximumCameraSpeed);
    controller.SetSpeed(0.0F);
    EXPECT_FLOAT_EQ(controller.Speed(), kMinimumCameraSpeed);
}

TEST(CameraControllerTest, OrbitKeepsDistanceAndCenter) {
    const Camera camera({-10.0F, -10.0F, 6.0F}, {1.0F, 2.0F, 0.0F}, kWorldUp);

    const Camera orbited = Orbit(camera, {40.0F, 25.0F});

    EXPECT_NEAR(orbited.Distance(), camera.Distance(), kTolerance);
    EXPECT_NEAR(glm::length(orbited.Center() - camera.Center()), 0.0F, kTolerance);
}

TEST(CameraControllerTest, HorizontalOrbitTurnsAroundWorldUp) {
    const Camera camera({-10.0F, -10.0F, 6.0F}, glm::vec3(0.0F), kWorldUp);

    const Camera orbited = Orbit(camera, {100.0F, 0.0F});

    EXPECT_NEAR(orbited.Eye().z, camera.Eye().z, kTolerance);
}

TEST(CameraControllerTest, OrbitDoesNotTiltOverThePole) {
    Camera camera({-10.0F, -10.0F, 6.0F}, glm::vec3(0.0F), kWorldUp);

    for (int i = 0; i < 100; ++i) {
        camera = Orbit(camera, {0.0F, 50.0F});
    }

    EXPECT_GT(camera.Up().z, 0.0F);
    EXPECT_FALSE(glm::any(glm::isnan(camera.Eye())));
}

TEST(CameraControllerTest, ZoomOutUndoesZoomIn) {
    const Camera camera({-10.0F, -10.0F, 6.0F}, glm::vec3(0.0F), kWorldUp);

    const Camera zoomed_in = ZoomToCenter(camera, 2.0F, 1.0F);
    EXPECT_NEAR(zoomed_in.Distance(), camera.Distance() * 0.85F * 0.85F, kTolerance);
    const Camera zoomed_out = ZoomToCenter(zoomed_in, -2.0F, 1.0F);

    EXPECT_NEAR(zoomed_out.Distance(), camera.Distance(), kTolerance);
    EXPECT_NEAR(glm::length(zoomed_out.Eye() - camera.Eye()), 0.0F, kTolerance);
}

TEST(CameraControllerTest, ZoomStepDependsOnTheSpeed) {
    EXPECT_FLOAT_EQ(ZoomFactorPerStep(1.0F), 0.85F);
    EXPECT_FLOAT_EQ(ZoomFactorPerStep(0.5F), 0.925F);
    EXPECT_FLOAT_EQ(ZoomFactorPerStep(0.0F), 1.0F - (0.15F * kMinimumCameraSpeed));
}

TEST(CameraControllerTest, ZoomNeverReachesTheCenter) {
    const Camera camera({-10.0F, 0.0F, 0.0F}, glm::vec3(0.0F), kWorldUp);

    const Camera zoomed = ZoomToCenter(camera, 1000.0F, 1.0F);

    EXPECT_NEAR(zoomed.Distance(), kMinimumCenterDistance, kTolerance);
    EXPECT_FALSE(glm::any(glm::isnan(zoomed.Eye())));
}

TEST(CameraControllerTest, ZeroZoomKeepsTheCamera) {
    const Camera camera({-10.0F, 0.0F, 3.0F}, glm::vec3(0.0F), kWorldUp);

    const Camera zoomed = ZoomToCenter(camera, 0.0F, 1.0F);

    EXPECT_NEAR(glm::length(zoomed.Eye() - camera.Eye()), 0.0F, 1e-7F);
}

}  // namespace
}  // namespace vecosim::scene
