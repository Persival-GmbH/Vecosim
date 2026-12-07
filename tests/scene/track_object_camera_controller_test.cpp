// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/track_object_camera_controller.h"

#include <array>
#include <vector>

#include <gtest/gtest.h>

#include "scene/osi_rotation.h"

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-4F;
constexpr float kPi = 3.1415927F;
constexpr float kHalfPi = 1.5707963F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected, const float tolerance = kTolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

TargetPose Target(const glm::vec3& position, const float yaw, const float pitch = 0.0F, const float roll = 0.0F) {
    return TargetPose {position, OsiRotationMatrix(yaw, pitch, roll), glm::vec3(0.0F)};
}

/// A position and an orientation of the tracked object along its path.
struct PathPoint {
    glm::vec3 position;
    float yaw = 0.0F;
    float pitch = 0.0F;
    float roll = 0.0F;
};

// Ported regression tests: the camera stands at the origin and looks along +y at a center 1 m away.
class TrackObjectCameraControllerTest : public ::testing::Test {
   protected:
    Camera camera_ {glm::vec3(0.0F), {0.0F, 1.0F, 0.0F}, kWorldUp};
    TrackObjectCameraController controller_ {camera_, kMaximumCameraSpeed};

    // Follows the object along its path, starting at its default view, and checks that the camera moves every frame.
    template <typename Check>
    void FollowPath(const std::vector<PathPoint>& path, Check check) {
        controller_.RequestDefaultView();
        for (const PathPoint& point : path) {
            const glm::vec3 eye_before = controller_.GetCamera().Eye();
            controller_.Follow(Target(point.position, point.yaw, point.pitch, point.roll));
            const Camera& camera = controller_.GetCamera();
            EXPECT_GT(glm::length(camera.Eye() - eye_before), kTolerance) << "the camera follows the object";
            ExpectNear(camera.Center(), point.position);
            check(point, camera);
        }
    }
};

TEST_F(TrackObjectCameraControllerTest, HasItsModeAndCamera) {
    EXPECT_EQ(controller_.Mode(), CameraMode::kTrackObject);
    ExpectNear(controller_.GetCamera().Eye(), camera_.Eye());
    ExpectNear(controller_.GetCamera().Center(), camera_.Center());
}

TEST_F(TrackObjectCameraControllerTest, TurnRotatesAroundTheObject) {
    struct Case {
        glm::vec2 delta;
        int horizontal;
        int vertical;
    };

    for (const Case& move : std::array<Case, 4> {{{{3.0F, 0.0F}, 1, 0}, {{-3.0F, 0.0F}, -1, 0}, {{0.0F, 3.0F}, 0, 1}, {{0.0F, -3.0F}, 0, -1}}}) {
        const Camera before = controller_.GetCamera();

        EXPECT_TRUE(controller_.Drag(move.delta, DragAction::kTurn));

        const Camera& after = controller_.GetCamera();
        const glm::vec3 front_cross = glm::cross(after.Front(), before.Front());
        ExpectNear(after.Center(), before.Center());
        if (move.horizontal != 0) {
            ExpectNear(glm::cross(after.Up(), before.Up()), glm::vec3(0.0F));
            EXPECT_GT(static_cast<float>(move.horizontal) * front_cross.z, 0.0F);
        } else {
            ExpectNear(glm::cross(after.Left(), before.Left()), glm::vec3(0.0F));
            EXPECT_GT(static_cast<float>(move.vertical) * front_cross.x, 0.0F);
        }
    }
    EXPECT_FALSE(controller_.Drag({0.0F, 0.0F}, DragAction::kTurn));
    EXPECT_FALSE(controller_.Drag({5.0F, 0.0F}, DragAction::kPan));
}

TEST_F(TrackObjectCameraControllerTest, StaysBehindAnObjectDrivingAlongX) {
    const std::vector<PathPoint> path {{{0.0F, 0.0F, 0.0F}}, {{20.0F, 0.0F, 0.0F}}, {{50.0F, 0.0F, 0.0F}}, {{20.0F, 0.0F, 0.0F}, kPi}, {{0.0F, 0.0F, 0.0F}, kPi}};
    FollowPath(path, [](const PathPoint& point, const Camera& camera) {
        if (point.yaw == 0.0F) {
            EXPECT_LT(camera.Eye().x, point.position.x);
        } else {
            EXPECT_GT(camera.Eye().x, point.position.x);
        }
    });
}

TEST_F(TrackObjectCameraControllerTest, StaysBehindAnObjectDrivingAlongY) {
    const std::vector<PathPoint> path {
        {{0.0F, 0.0F, 0.0F}, kHalfPi}, {{0.0F, 20.0F, 0.0F}, kHalfPi}, {{0.0F, 50.0F, 0.0F}, kHalfPi}, {{0.0F, 20.0F, 0.0F}, -kHalfPi}, {{0.0F, 0.0F, 0.0F}, -kHalfPi}};
    FollowPath(path, [](const PathPoint& point, const Camera& camera) {
        if (point.yaw > 0.0F) {
            EXPECT_LT(camera.Eye().y, point.position.y);
        } else {
            EXPECT_GT(camera.Eye().y, point.position.y);
        }
    });
}

TEST_F(TrackObjectCameraControllerTest, KeepsItsOffsetInTheFrameOfAnObjectMovingAlongZ) {
    // Pointing up (pitch -90 degrees), then also rolled half a turn around its own (vertical) forward axis: the camera
    // stays behind, i.e. below the object, and changes to the other side of it.
    const std::vector<PathPoint> path {{{0.0F, 0.0F, 0.0F}, 0.0F, -kHalfPi},
                                       {{0.0F, 0.0F, 20.0F}, 0.0F, -kHalfPi},
                                       {{0.0F, 0.0F, 50.0F}, 0.0F, -kHalfPi},
                                       {{0.0F, 0.0F, 20.0F}, 0.0F, -kHalfPi, kPi},
                                       {{0.0F, 0.0F, 0.0F}, 0.0F, -kHalfPi, kPi}};
    FollowPath(path, [](const PathPoint& point, const Camera& camera) {
        EXPECT_LT(camera.Eye().z, point.position.z);
        if (point.roll == 0.0F) {
            EXPECT_GT(camera.Eye().y, point.position.y);
        } else {
            EXPECT_LT(camera.Eye().y, point.position.y);
        }
    });
}

TEST_F(TrackObjectCameraControllerTest, FollowsTheOrientationExactly) {
    controller_.RequestDefaultView();
    const TargetPose start {{1.0F, 2.0F, 0.0F}, OsiRotationMatrix(0.2F, 0.1F, -0.1F), {4.0F, 2.0F, 1.5F}};
    controller_.Follow(start);
    const glm::vec3 offset_in_object_frame = glm::transpose(start.rotation) * (controller_.GetCamera().Eye() - start.position);

    const TargetPose later {{30.0F, -4.0F, 1.0F}, OsiRotationMatrix(1.3F, -0.2F, 0.3F), {4.0F, 2.0F, 1.5F}};
    controller_.Follow(later);

    ExpectNear(glm::transpose(later.rotation) * (controller_.GetCamera().Eye() - later.position), offset_in_object_frame, 1e-3F);
    ExpectNear(offset_in_object_frame, DefaultCameraOffset(start.dimension), 1e-3F);
}

TEST_F(TrackObjectCameraControllerTest, FirstFollowKeepsTheWorldOffset) {
    const glm::vec3 offset = camera_.Eye() - camera_.Center();

    controller_.Follow(Target({10.0F, 10.0F, 0.0F}, 1.0F));

    ExpectNear(controller_.GetCamera().Eye() - controller_.GetCamera().Center(), offset);
    ExpectNear(controller_.GetCamera().Center(), {10.0F, 10.0F, 0.0F});
}

TEST_F(TrackObjectCameraControllerTest, KeepsAUserRotationWhileFollowing) {
    controller_.RequestDefaultView();
    controller_.Follow(Target(glm::vec3(0.0F), 0.0F));
    controller_.Drag({100.0F, 0.0F}, DragAction::kTurn);
    const glm::vec3 offset = controller_.GetCamera().Eye() - controller_.GetCamera().Center();

    controller_.Follow(Target({10.0F, 0.0F, 0.0F}, 0.0F));

    ExpectNear(controller_.GetCamera().Eye() - controller_.GetCamera().Center(), offset);
}

TEST_F(TrackObjectCameraControllerTest, WheelZoomsTowardsTheObject) {
    TrackObjectCameraController controller(Camera(glm::vec3(0.0F), {1.0F, 0.0F, 0.0F}, kWorldUp), kMaximumCameraSpeed);

    controller.Scroll(1.0F);

    EXPECT_GT(controller.GetCamera().Eye().x, 0.0F);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().y, 0.0F);
    EXPECT_FLOAT_EQ(controller.GetCamera().Eye().z, 0.0F);
}

TEST_F(TrackObjectCameraControllerTest, StartsOverBehindAnObjectThatPitchesTheOffsetStraightUp) {
    // Behind the object, level with it; pitching the object nose down by 90 degrees turns the offset straight up.
    controller_.SetCamera(Camera({-10.0F, 0.0F, 0.0F}, glm::vec3(0.0F), kWorldUp));
    controller_.Follow(Target(glm::vec3(0.0F), 0.0F));

    const TargetPose pitched = Target(glm::vec3(0.0F), 0.0F, kHalfPi);
    controller_.Follow(pitched);

    ExpectNear(controller_.GetCamera().Eye(), DefaultObjectCamera(pitched).Eye(), 1e-3F);
    ExpectNear(controller_.GetCamera().Center(), glm::vec3(0.0F));
}

TEST_F(TrackObjectCameraControllerTest, AForgottenTargetDoesNotTurnTheOffsetOnReturn) {
    controller_.RequestDefaultView();
    controller_.Follow(Target(glm::vec3(0.0F), 0.0F));
    const glm::vec3 offset = controller_.GetCamera().Eye() - controller_.GetCamera().Center();

    controller_.ForgetTarget();
    controller_.Follow(Target({10.0F, 0.0F, 0.0F}, kHalfPi));

    ExpectNear(controller_.GetCamera().Eye() - controller_.GetCamera().Center(), offset);
}

}  // namespace
}  // namespace vecosim::scene
