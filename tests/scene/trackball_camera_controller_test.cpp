// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/trackball_camera_controller.h"

#include <array>

#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-4F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected, const float tolerance = kTolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

void ExpectSameOrientation(const Camera& actual, const Camera& expected) {
    ExpectNear(glm::cross(actual.Front(), expected.Front()), glm::vec3(0.0F));
    ExpectNear(glm::cross(actual.Left(), expected.Left()), glm::vec3(0.0F));
    ExpectNear(glm::cross(actual.Up(), expected.Up()), glm::vec3(0.0F));
}

// Ported regression tests: the camera stands at the origin and looks along +y at a center 1 m away.
class TrackballCameraControllerTest : public ::testing::Test {
   protected:
    Camera camera_ {glm::vec3(0.0F), {0.0F, 1.0F, 0.0F}, kWorldUp};
    TrackballCameraController controller_ {camera_, kMaximumCameraSpeed};
};

TEST_F(TrackballCameraControllerTest, HasItsModeAndCamera) {
    EXPECT_EQ(controller_.Mode(), CameraMode::kPanAndRotate);
    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye());
    ExpectNear(controller_.GetCamera().Center(), camera_.Center());
}

TEST_F(TrackballCameraControllerTest, PanMovesInTheViewPlaneScaledByTheDistance) {
    for (const glm::vec2 delta : std::array<glm::vec2, 4> {{{50.0F, 0.0F}, {-50.0F, 0.0F}, {0.0F, 50.0F}, {0.0F, -50.0F}}}) {
        const Camera before = controller_.GetCamera();

        EXPECT_TRUE(controller_.Drag(delta, DragAction::kPan));

        const Camera& after = controller_.GetCamera();
        const glm::vec3 expected_offset = (TrackballCameraController::kPanPerPixel * before.Distance()) * ((delta.x * before.Left()) + (delta.y * before.Up()));
        ExpectNear(after.Eye() - before.Eye(), expected_offset);
        ExpectNear(after.Center() - before.Center(), expected_offset);
        ExpectSameOrientation(after, before);
    }
}

TEST_F(TrackballCameraControllerTest, AltDragZoomsAlongTheViewDirection) {
    for (const float delta_x : {50.0F, -50.0F, 0.0F}) {
        const Camera before = controller_.GetCamera();

        controller_.Drag({delta_x, 0.0F}, DragAction::kZoom);

        const Camera& after = controller_.GetCamera();
        const float delta_y = after.Eye().y - before.Eye().y;
        if (delta_x > 0.0F) {
            EXPECT_GT(delta_y, 0.0F);
        } else if (delta_x < 0.0F) {
            EXPECT_LT(delta_y, 0.0F);
        } else {
            EXPECT_EQ(delta_y, 0.0F);
        }
        EXPECT_EQ(after.Eye().x, before.Eye().x);
        EXPECT_EQ(after.Eye().z, before.Eye().z);
        ExpectNear(after.Center(), before.Center());
        ExpectSameOrientation(after, before);
    }
}

TEST_F(TrackballCameraControllerTest, AltDragNeverPassesTheCenter) {
    controller_.Drag({10000.0F, 0.0F}, DragAction::kZoom);

    EXPECT_NEAR(controller_.GetCamera().Distance(), kMinimumCenterDistance, kTolerance);
    EXPECT_GT(controller_.GetCamera().Front().y, 0.0F);
    EXPECT_FALSE(controller_.Drag({100.0F, 0.0F}, DragAction::kZoom));
}

TEST_F(TrackballCameraControllerTest, TurnRotatesAroundTheCenter) {
    struct Case {
        glm::vec2 delta;
        int horizontal;  // sign of the expected turn around the up axis
        int vertical;    // sign of the expected tilt around the left axis
    };

    for (const Case& move : std::array<Case, 4> {{{{3.0F, 0.0F}, 1, 0}, {{-3.0F, 0.0F}, -1, 0}, {{0.0F, 3.0F}, 0, 1}, {{0.0F, -3.0F}, 0, -1}}}) {
        const Camera before = controller_.GetCamera();

        EXPECT_TRUE(controller_.Drag(move.delta, DragAction::kTurn));

        const Camera& after = controller_.GetCamera();
        const glm::vec3 front_cross = glm::cross(after.Front(), before.Front());
        ExpectNear(after.Center(), before.Center());
        EXPECT_NEAR(after.Distance(), before.Distance(), kTolerance);
        if (move.horizontal != 0) {
            ExpectNear(glm::cross(after.Up(), before.Up()), glm::vec3(0.0F));  // the up vector stays parallel
            EXPECT_GT(static_cast<float>(move.horizontal) * front_cross.z, 0.0F);
        } else {
            ExpectNear(glm::cross(after.Left(), before.Left()), glm::vec3(0.0F));  // the left vector stays parallel
            EXPECT_GT(static_cast<float>(move.vertical) * front_cross.x, 0.0F);
        }
    }
    EXPECT_FALSE(controller_.Drag({0.0F, 0.0F}, DragAction::kTurn));
}

TEST_F(TrackballCameraControllerTest, WheelZoomsTowardsTheCenter) {
    TrackballCameraController controller(Camera(glm::vec3(0.0F), {1.0F, 0.0F, 0.0F}, kWorldUp), kMaximumCameraSpeed);

    controller.Scroll(1.0F);

    EXPECT_GT(controller.GetCamera().Eye().x, 0.0F);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().y, 0.0F);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().z, 0.0F);
    EXPECT_NEAR(controller.GetCamera().Distance(), 0.85F, kTolerance);
}

TEST_F(TrackballCameraControllerTest, ZeroWheelStepsKeepTheCamera) {
    controller_.Scroll(0.0F);

    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye(), 1e-7F);
}

TEST_F(TrackballCameraControllerTest, WheelZoomOutUndoesZoomIn) {
    controller_.SetSpeed(0.3F);

    controller_.Scroll(3.0F);
    controller_.Scroll(-3.0F);

    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye());
}

TEST_F(TrackballCameraControllerTest, KeysDoNotMove) {
    MovementKeys keys;
    keys.forward = true;

    EXPECT_FALSE(controller_.Move(keys, 1.0F));
}

}  // namespace
}  // namespace vecosim::scene
