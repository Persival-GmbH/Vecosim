// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_manager.h"

#include <gtest/gtest.h>

#include "scene/osi_rotation.h"

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-4F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected, const float tolerance = kTolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

void ExpectSameCamera(const Camera& actual, const Camera& expected) {
    ExpectNear(actual.Eye(), expected.Eye());
    ExpectNear(actual.Center(), expected.Center());
}

TrackableObject Object(const std::uint64_t id, const glm::vec3& position, const float yaw = 0.0F) {
    return TrackableObject {id, TargetPose {position, OsiRotationMatrix(yaw, 0.0F, 0.0F), {4.0F, 2.0F, 1.5F}}};
}

CameraScene Scene(std::vector<TrackableObject> objects, const std::optional<std::uint64_t> host_id = std::nullopt) {
    CameraScene scene;
    scene.host_id = host_id;
    scene.objects = std::move(objects);
    return scene;
}

/// Opens a scene as for the first frame of a trace.
void OpenScene(CameraManager& manager, CameraScene scene, const std::optional<Bounds>& bounds = std::nullopt) {
    manager.StartNewScene();
    manager.ShowScene(std::move(scene));
    manager.Reset(bounds);
}

TEST(CameraManagerTest, SwitchesModes) {
    CameraManager manager(CameraMode::kPanAndRotate);
    EXPECT_EQ(manager.Mode(), CameraMode::kPanAndRotate);

    manager.SetMode(CameraMode::kFirstPerson);
    EXPECT_EQ(manager.Mode(), CameraMode::kFirstPerson);
    manager.SetMode(CameraMode::kTrackObject);
    EXPECT_EQ(manager.Mode(), CameraMode::kTrackObject);
}

TEST(CameraManagerTest, SwitchingModesKeepsPoseAndSpeed) {
    CameraManager manager(CameraMode::kPanAndRotate, 0.4F);
    const Camera camera({-5.0F, 3.0F, 2.0F}, {1.0F, 1.0F, 0.0F}, kWorldUp);
    manager.SetCamera(camera);

    manager.SetMode(CameraMode::kFirstPerson);

    ExpectSameCamera(manager.GetCamera(), camera);
    EXPECT_FLOAT_EQ(manager.Speed(), 0.4F);
}

TEST(CameraManagerTest, EveryModeMovesForwardWithTheWheel) {
    for (const auto mode : {CameraMode::kFirstPerson, CameraMode::kPanAndRotate, CameraMode::kTrackObject}) {
        CameraManager manager(mode);
        manager.SetCamera(Camera(glm::vec3(0.0F), {1.0F, 0.0F, 0.0F}, kWorldUp));

        manager.Scroll(1.0F);

        const glm::vec3 eye = manager.GetCamera().Eye();
        EXPECT_GT(eye.x, 0.0F) << static_cast<int>(mode);
        EXPECT_FLOAT_EQ(eye.y, 0.0F);
        EXPECT_FLOAT_EQ(eye.z, 0.0F);
    }
}

TEST(CameraManagerTest, ZeroWheelStepsKeepTheCamera) {
    CameraManager manager(CameraMode::kPanAndRotate);
    const Camera camera = manager.GetCamera();

    manager.Scroll(0.0F);

    ExpectNear(manager.GetCamera().Eye(), camera.Eye(), 1e-7F);
}

TEST(CameraManagerTest, OnlyFirstPersonMovesWithKeys) {
    MovementKeys keys;
    keys.forward = true;
    CameraManager manager(CameraMode::kPanAndRotate);
    EXPECT_FALSE(manager.Move(keys, 0.1F));

    manager.SetMode(CameraMode::kFirstPerson);
    EXPECT_TRUE(manager.Move(keys, 0.1F));
}

TEST(CameraManagerTest, OpeningASceneShowsTheDefaultViewOfTheHostInEveryMode) {
    const CameraScene scene = Scene({Object(3, {50.0F, 0.0F, 0.0F}), Object(111, {10.0F, 5.0F, 0.0F}, 0.5F)}, 111);
    const Camera expected = DefaultObjectCamera(scene.objects[1].pose);
    for (const auto mode : {CameraMode::kFirstPerson, CameraMode::kPanAndRotate, CameraMode::kTrackObject}) {
        CameraManager manager(mode);

        OpenScene(manager, scene);

        ExpectSameCamera(manager.GetCamera(), expected);
    }
}

TEST(CameraManagerTest, OpeningASceneWithoutHostFitsTheBounds) {
    CameraManager manager(CameraMode::kPanAndRotate);
    const Bounds bounds {{0.0F, 0.0F, 0.0F}, {100.0F, 20.0F, 2.0F}};

    OpenScene(manager, Scene({Object(3, {50.0F, 0.0F, 0.0F})}), bounds);

    ExpectSameCamera(manager.GetCamera(), FitBoundsCamera(bounds));
}

TEST(CameraManagerTest, ResetWithoutObjectsOrBoundsKeepsTheCamera) {
    CameraManager manager(CameraMode::kTrackObject);
    const Camera camera = manager.GetCamera();

    manager.Reset(std::nullopt);

    ExpectSameCamera(manager.GetCamera(), camera);
}

TEST(CameraManagerTest, ResetReturnsToTheDefaultView) {
    CameraManager manager(CameraMode::kFirstPerson);
    const CameraScene scene = Scene({Object(1, {10.0F, 5.0F, 0.0F})}, 1);
    OpenScene(manager, scene);
    manager.Drag({100.0F, 30.0F}, DragAction::kTurn);
    manager.Scroll(3.0F);

    manager.Reset(std::nullopt);

    ExpectSameCamera(manager.GetCamera(), DefaultObjectCamera(scene.objects[0].pose));
}

TEST(CameraManagerTest, TrackObjectFollowsTheHostByDefault) {
    CameraManager manager(CameraMode::kTrackObject);
    OpenScene(manager, Scene({Object(3, {0.0F, 0.0F, 0.0F}), Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    EXPECT_EQ(manager.TrackedObject(), 7U);

    for (int step = 1; step < 5; ++step) {
        const float x = 20.0F * static_cast<float>(step);
        const glm::vec3 eye_before = manager.GetCamera().Eye();
        manager.ShowScene(Scene({Object(3, {0.0F, 0.0F, 0.0F}), Object(7, {x, 0.0F, 0.0F})}, 7));

        ExpectNear(manager.GetCamera().Center(), {x, 0.0F, 0.0F});
        EXPECT_GT(glm::length(manager.GetCamera().Eye() - eye_before), kTolerance);
    }
}

TEST(CameraManagerTest, CameraStaysWhileTheTrackedObjectIsMissing) {
    CameraManager manager(CameraMode::kTrackObject);
    OpenScene(manager, Scene({Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    const Camera camera = manager.GetCamera();

    manager.ShowScene(Scene({}, 7));

    ExpectSameCamera(manager.GetCamera(), camera);
    EXPECT_EQ(manager.TrackedObject(), 7U);
}

TEST(CameraManagerTest, TracksTheFirstObjectWithoutHost) {
    CameraManager manager(CameraMode::kTrackObject);
    EXPECT_FALSE(manager.TrackedObject());

    OpenScene(manager, Scene({Object(4, {10.0F, 0.0F, 0.0F}), Object(2, {0.0F, 0.0F, 0.0F})}));

    EXPECT_EQ(manager.TrackedObject(), 4U);
    ExpectNear(manager.GetCamera().Center(), {10.0F, 0.0F, 0.0F});
}

TEST(CameraManagerTest, ChoosingAnObjectJumpsToItsDefaultView) {
    CameraManager manager(CameraMode::kTrackObject);
    const CameraScene scene = Scene({Object(3, {0.0F, 30.0F, 0.0F}, 1.0F), Object(7, {10.0F, 0.0F, 0.0F})}, 7);
    OpenScene(manager, scene);

    manager.SetTrackedObject(3);

    EXPECT_EQ(manager.TrackedObject(), 3U);
    ExpectSameCamera(manager.GetCamera(), DefaultObjectCamera(scene.objects[0].pose));
}

TEST(CameraManagerTest, ResetInTrackObjectModeShowsTheTrackedObject) {
    CameraManager manager(CameraMode::kTrackObject);
    const CameraScene scene = Scene({Object(3, {0.0F, 30.0F, 0.0F}, 1.0F), Object(7, {10.0F, 0.0F, 0.0F})}, 7);
    OpenScene(manager, scene);
    manager.SetTrackedObject(3);
    manager.Drag({200.0F, 0.0F}, DragAction::kTurn);

    manager.Reset(std::nullopt);

    ExpectSameCamera(manager.GetCamera(), DefaultObjectCamera(scene.objects[0].pose));
}

TEST(CameraManagerTest, SwitchingToTrackObjectKeepsTheOffsetAndMovesToTheObject) {
    CameraManager manager(CameraMode::kPanAndRotate);
    OpenScene(manager, Scene({Object(7, {10.0F, 0.0F, 0.0F}, 0.7F)}, 7));
    manager.Drag({80.0F, 10.0F}, DragAction::kPan);
    const glm::vec3 offset = manager.GetCamera().Eye() - manager.GetCamera().Center();

    manager.SetMode(CameraMode::kTrackObject);

    ExpectNear(manager.GetCamera().Center(), {10.0F, 0.0F, 0.0F});
    ExpectNear(manager.GetCamera().Eye() - manager.GetCamera().Center(), offset);
}

TEST(CameraManagerTest, ReportsChangesOfTheTrackingTargets) {
    CameraManager manager(CameraMode::kTrackObject);
    manager.StartNewScene();

    EXPECT_TRUE(manager.ShowScene(Scene({Object(1, glm::vec3(0.0F))}, 1)));
    EXPECT_FALSE(manager.ShowScene(Scene({Object(1, glm::vec3(1.0F))}, 1)));
    EXPECT_TRUE(manager.ShowScene(Scene({Object(1, glm::vec3(2.0F)), Object(2, glm::vec3(0.0F))}, 1)));
    ASSERT_EQ(manager.TrackingTargets().size(), 2U);
    EXPECT_TRUE(manager.TrackingTargets()[0].host);
}

TEST(CameraManagerTest, StartingANewSceneForgetsTheChosenObject) {
    CameraManager manager(CameraMode::kTrackObject);
    OpenScene(manager, Scene({Object(3, glm::vec3(0.0F)), Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    manager.SetTrackedObject(3);

    OpenScene(manager, Scene({Object(3, glm::vec3(0.0F)), Object(7, {10.0F, 0.0F, 0.0F})}, 7));

    EXPECT_EQ(manager.TrackedObject(), 7U);
}

TEST(CameraManagerTest, ResetWaitsForAMissingTrackedObject) {
    CameraManager manager(CameraMode::kTrackObject);
    OpenScene(manager, Scene({Object(3, {0.0F, 30.0F, 0.0F}), Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    manager.SetTrackedObject(3);
    manager.ShowScene(Scene({Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    const Camera camera = manager.GetCamera();

    manager.Reset(std::nullopt);
    ExpectSameCamera(manager.GetCamera(), camera);

    const TrackableObject returned = Object(3, {0.0F, 40.0F, 0.0F}, 1.0F);
    manager.ShowScene(Scene({returned, Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    ExpectSameCamera(manager.GetCamera(), DefaultObjectCamera(returned.pose));
}

TEST(CameraManagerTest, AReturningObjectKeepsTheWorldOffset) {
    CameraManager manager(CameraMode::kTrackObject);
    OpenScene(manager, Scene({Object(7, {10.0F, 0.0F, 0.0F})}, 7));
    const glm::vec3 offset = manager.GetCamera().Eye() - manager.GetCamera().Center();
    manager.ShowScene(Scene({}, 7));

    manager.ShowScene(Scene({Object(7, {20.0F, 0.0F, 0.0F}, 2.0F)}, 7));

    ExpectNear(manager.GetCamera().Eye() - manager.GetCamera().Center(), offset);
}

}  // namespace
}  // namespace vecosim::scene
