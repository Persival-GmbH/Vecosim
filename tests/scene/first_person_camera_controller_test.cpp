// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/first_person_camera_controller.h"

#include <cmath>

#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-4F;
/// One frame of the key timer.
constexpr float kFrameSeconds = 0.015F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected, const float tolerance = kTolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

void ExpectParallel(const glm::vec3& a, const glm::vec3& b) { ExpectNear(glm::cross(glm::normalize(a), glm::normalize(b)), glm::vec3(0.0F), 1e-6F); }

// Ported regression tests: the camera stands at the origin and looks along +y (to the left in the OSI world frame).
class FirstPersonCameraControllerTest : public ::testing::Test {
   protected:
    Camera camera_ {glm::vec3(0.0F), {0.0F, 1.0F, 0.0F}, kWorldUp};
    FirstPersonCameraController controller_ {camera_, kMaximumCameraSpeed};

    glm::vec3 MoveOneFrame(const MovementKeys& keys) {
        EXPECT_TRUE(controller_.Move(keys, kFrameSeconds));
        const glm::vec3 moved = controller_.GetCamera().Eye();
        EXPECT_GT(glm::length(moved - camera_.Eye()), kTolerance);
        return moved;
    }

    void DragOnce(const glm::vec2& cursor_delta) {
        EXPECT_TRUE(controller_.Drag(cursor_delta, DragAction::kTurn));
        ExpectNear(controller_.GetCamera().Eye(), glm::vec3(0.0F));
    }
};

TEST_F(FirstPersonCameraControllerTest, HasItsModeAndCamera) {
    EXPECT_EQ(controller_.Mode(), CameraMode::kFirstPerson);
    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye());
    ExpectNear(controller_.GetCamera().Center(), camera_.Center());
    ExpectNear(controller_.GetCamera().Up(), camera_.Up());
}

TEST_F(FirstPersonCameraControllerTest, KeyWMovesForward) {
    MovementKeys keys;
    keys.forward = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_GT(moved.y, 0.0F);
    ExpectParallel(moved, camera_.Front());
}

TEST_F(FirstPersonCameraControllerTest, KeyAMovesLeft) {
    MovementKeys keys;
    keys.left = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_LT(moved.x, 0.0F);
    ExpectParallel(moved, camera_.Left());
}

TEST_F(FirstPersonCameraControllerTest, KeySMovesBackward) {
    MovementKeys keys;
    keys.backward = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_LT(moved.y, 0.0F);
    ExpectParallel(moved, camera_.Front());
}

TEST_F(FirstPersonCameraControllerTest, KeyDMovesRight) {
    MovementKeys keys;
    keys.right = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_GT(moved.x, 0.0F);
    ExpectParallel(moved, camera_.Left());
}

TEST_F(FirstPersonCameraControllerTest, KeyEMovesUp) {
    MovementKeys keys;
    keys.up = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_GT(moved.z, 0.0F);
    ExpectParallel(moved, camera_.Up());
}

TEST_F(FirstPersonCameraControllerTest, KeyQMovesDown) {
    MovementKeys keys;
    keys.down = true;
    const glm::vec3 moved = MoveOneFrame(keys);
    EXPECT_LT(moved.z, 0.0F);
    ExpectParallel(moved, camera_.Up());
}

TEST_F(FirstPersonCameraControllerTest, MovementFollowsTheElapsedTimeAtTheFormerFrameSpeed) {
    MovementKeys keys;
    keys.forward = true;

    // One 15 ms frame at full speed moved 0.015 m + 1.5 m.
    controller_.Move(keys, kFrameSeconds);
    EXPECT_NEAR(controller_.GetCamera().Eye().y, 1.515F, kTolerance);
    controller_.Move(keys, 1.0F);
    EXPECT_NEAR(controller_.GetCamera().Eye().y, 1.515F + 101.0F, 1e-3F);

    controller_.SetSpeed(kMinimumCameraSpeed);
    controller_.Move(keys, 1.0F);
    EXPECT_NEAR(controller_.GetCamera().Eye().y, 1.515F + 101.0F + 2.0F, 1e-3F);
}

TEST_F(FirstPersonCameraControllerTest, OppositeOrNoKeysDoNotMove) {
    MovementKeys keys;
    EXPECT_FALSE(controller_.Move(keys, kFrameSeconds));
    keys.forward = true;
    keys.backward = true;
    EXPECT_FALSE(controller_.Move(keys, kFrameSeconds));
    keys.backward = false;
    EXPECT_FALSE(controller_.Move(keys, 0.0F));
    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye());
}

TEST_F(FirstPersonCameraControllerTest, MouseRightLooksRight) {
    DragOnce({50.0F, 0.0F});
    ExpectNear(controller_.GetCamera().Up(), camera_.Up());
    EXPECT_GT(glm::cross(controller_.GetCamera().Front(), camera_.Front()).z, 0.0F);
}

TEST_F(FirstPersonCameraControllerTest, MouseLeftLooksLeft) {
    DragOnce({-50.0F, 0.0F});
    ExpectNear(controller_.GetCamera().Up(), camera_.Up());
    EXPECT_LT(glm::cross(controller_.GetCamera().Front(), camera_.Front()).z, 0.0F);
}

TEST_F(FirstPersonCameraControllerTest, MouseDownLooksDown) {
    DragOnce({0.0F, 50.0F});
    ExpectNear(controller_.GetCamera().Left(), camera_.Left());
    EXPECT_GT(glm::cross(controller_.GetCamera().Front(), camera_.Front()).x, 0.0F);
    EXPECT_LT(controller_.GetCamera().Front().z, 0.0F);
}

TEST_F(FirstPersonCameraControllerTest, MouseUpLooksUp) {
    DragOnce({0.0F, -50.0F});
    ExpectNear(controller_.GetCamera().Left(), camera_.Left());
    EXPECT_LT(glm::cross(controller_.GetCamera().Front(), camera_.Front()).x, 0.0F);
    EXPECT_GT(controller_.GetCamera().Front().z, 0.0F);
}

TEST_F(FirstPersonCameraControllerTest, LookingUpOrDownStopsShortOfVertical) {
    for (const float direction : {1.0F, -1.0F}) {
        for (int i = 0; i < 100; ++i) {
            controller_.Drag({0.0F, direction * 50.0F}, DragAction::kTurn);
        }
        const Camera& camera = controller_.GetCamera();
        EXPECT_NEAR(std::abs(std::asin(camera.Front().z)), FirstPersonCameraController::kMaximumPitch, 1e-3F);
        EXPECT_GT(camera.Up().z, 0.0F) << "the view must not turn over";
        EXPECT_NEAR(camera.Left().z, 0.0F, kTolerance) << "no roll";
    }
}

TEST_F(FirstPersonCameraControllerTest, ASteeperViewMayOnlyFlatten) {
    // E.g. from Pan & Rotate, looking almost straight down.
    controller_.SetCamera(Camera({0.0F, -0.001F, 10.0F}, glm::vec3(0.0F), kWorldUp));
    const float pitch = std::asin(controller_.GetCamera().Front().z);
    ASSERT_LT(pitch, -FirstPersonCameraController::kMaximumPitch);

    controller_.Drag({0.0F, 10.0F}, DragAction::kTurn);
    EXPECT_NEAR(std::asin(controller_.GetCamera().Front().z), pitch, 1e-3F);

    controller_.Drag({0.0F, -10.0F}, DragAction::kTurn);
    EXPECT_NEAR(std::asin(controller_.GetCamera().Front().z), pitch + 0.1F, 1e-3F);
}

TEST_F(FirstPersonCameraControllerTest, OnlyTurnDragsChangeTheCamera) {
    EXPECT_FALSE(controller_.Drag({50.0F, 50.0F}, DragAction::kPan));
    EXPECT_FALSE(controller_.Drag({50.0F, 50.0F}, DragAction::kZoom));
    EXPECT_FALSE(controller_.Drag({0.0F, 0.0F}, DragAction::kTurn));
    ExpectNear(controller_.GetCamera().Center(), camera_.Center());
}

TEST(FirstPersonCameraControllerScrollTest, WheelMovesAlongTheViewDirection) {
    FirstPersonCameraController controller(Camera(glm::vec3(0.0F), {1.0F, 0.0F, 0.0F}, kWorldUp), kMaximumCameraSpeed);

    controller.Scroll(1.5F);

    EXPECT_NEAR(controller.GetCamera().Eye().x, 1.5F * 1.515F, kTolerance);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().y, 0.0F);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().z, 0.0F);
}

TEST(FirstPersonCameraControllerScrollTest, StepDistanceDependsOnTheSpeed) {
    EXPECT_FLOAT_EQ(FirstPersonCameraController::StepDistance(1.0F), 1.515F);
    EXPECT_FLOAT_EQ(FirstPersonCameraController::StepDistance(0.01F), 0.03F);
    EXPECT_FLOAT_EQ(FirstPersonCameraController::MetersPerSecond(0.01F), 2.0F);
}

TEST_F(FirstPersonCameraControllerTest, LookingAroundNeverRolls) {
    for (int i = 0; i < 1000; ++i) {
        controller_.Drag({37.0F, (i % 2 == 0) ? 23.0F : -19.0F}, DragAction::kTurn);
    }

    const Camera& camera = controller_.GetCamera();
    EXPECT_NEAR(camera.Left().z, 0.0F, 1e-5F);
    EXPECT_NEAR(glm::dot(camera.Up(), camera.Front()), 0.0F, 1e-5F);
    EXPECT_NEAR(glm::length(camera.Up()), 1.0F, 1e-5F);
}

}  // namespace
}  // namespace vecosim::scene
