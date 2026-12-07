// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_scene.h"

#include <cmath>

#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kTolerance = 1e-5F;

CameraScene SceneWith(const std::vector<std::uint64_t>& ids, const std::optional<std::uint64_t> host_id = std::nullopt) {
    CameraScene scene;
    scene.host_id = host_id;
    for (const auto id : ids) {
        scene.objects.push_back(TrackableObject {id, TargetPose {}});
    }
    return scene;
}

TEST(CameraSceneTest, TakesTheHostVehicleOfTheSensorView) {
    osi3::SensorData sensor_data;
    auto* sensor_view = sensor_data.add_sensor_view();
    sensor_view->mutable_host_vehicle_id()->set_value(0);
    sensor_view->mutable_global_ground_truth()->add_moving_object()->mutable_id()->set_value(0);

    const CameraScene scene = CameraSceneOf(sensor_data);

    EXPECT_EQ(scene.host_id, 0U);
    EXPECT_EQ(scene.objects.size(), 1U);
    EXPECT_FALSE(CameraSceneOf(osi3::SensorData {}).host_id.has_value());
}

TEST(CameraSceneTest, TakesTheMovingObjectsAndTheHostVehicle) {
    osi3::GroundTruth ground_truth;
    ground_truth.mutable_host_vehicle_id()->set_value(7);
    auto* object = ground_truth.add_moving_object();
    object->mutable_id()->set_value(7);
    object->mutable_base()->mutable_position()->set_x(1.0);
    object->mutable_base()->mutable_position()->set_y(2.0);
    object->mutable_base()->mutable_position()->set_z(0.5);
    object->mutable_base()->mutable_dimension()->set_length(4.0);
    object->mutable_base()->mutable_dimension()->set_width(2.0);
    object->mutable_base()->mutable_dimension()->set_height(1.5);
    object->mutable_base()->mutable_orientation()->set_yaw(1.5707963);
    ground_truth.add_moving_object()->mutable_id()->set_value(9);

    const CameraScene scene = CameraSceneOf(ground_truth);

    EXPECT_EQ(scene.host_id, 7U);
    ASSERT_EQ(scene.objects.size(), 2U);
    EXPECT_EQ(scene.objects[0].id, 7U);
    EXPECT_EQ(scene.objects[1].id, 9U);
    const TargetPose& pose = scene.objects[0].pose;
    EXPECT_NEAR(glm::length(pose.position - glm::vec3(1.0F, 2.0F, 0.5F)), 0.0F, kTolerance);
    EXPECT_NEAR(glm::length(pose.dimension - glm::vec3(4.0F, 2.0F, 1.5F)), 0.0F, kTolerance);
    EXPECT_NEAR(glm::length(pose.rotation * glm::vec3(1.0F, 0.0F, 0.0F) - glm::vec3(0.0F, 1.0F, 0.0F)), 0.0F, kTolerance);  // heading left
}

TEST(CameraSceneTest, HasNoHostWithoutHostVehicleId) { EXPECT_FALSE(CameraSceneOf(osi3::GroundTruth()).host_id); }

TEST(CameraSceneTest, FindsTargetsById) {
    const CameraScene scene = SceneWith({3, 5});

    EXPECT_TRUE(FindTarget(scene, 5));
    EXPECT_FALSE(FindTarget(scene, 4));
}

TEST(CameraSceneTest, LabelsMarkTheHostAndAbsentObjects) {
    EXPECT_EQ(TrackingTargetLabel(TrackingTarget {12, false, true}), "12");
    EXPECT_EQ(TrackingTargetLabel(TrackingTarget {12, true, true}), "12 (host)");
    EXPECT_EQ(TrackingTargetLabel(TrackingTarget {12, false, false}), "12 (not in frame)");
    EXPECT_EQ(TrackingTargetLabel(TrackingTarget {12, true, false}), "12 (host) (not in frame)");
}

TEST(TrackingTargetsTest, KeepsObjectsInTheOrderOfTheirFirstAppearance) {
    TrackingTargets targets;

    EXPECT_TRUE(targets.Update(SceneWith({5, 2}, 2)));
    EXPECT_TRUE(targets.Update(SceneWith({2, 9})));

    const auto& entries = targets.Entries();
    ASSERT_EQ(entries.size(), 3U);
    EXPECT_EQ(entries[0], (TrackingTarget {5, false, false}));
    EXPECT_EQ(entries[1], (TrackingTarget {2, false, true}));
    EXPECT_EQ(entries[2], (TrackingTarget {9, false, true}));
}

TEST(TrackingTargetsTest, MarksTheHostAndReportsOnlyChanges) {
    TrackingTargets targets;
    EXPECT_TRUE(targets.Update(SceneWith({1, 2}, 2)));

    EXPECT_FALSE(targets.Update(SceneWith({2, 1}, 2)));
    EXPECT_EQ(targets.Entries()[1], (TrackingTarget {2, true, true}));

    EXPECT_TRUE(targets.Update(SceneWith({1}, 2)));
    EXPECT_EQ(targets.Entries()[1], (TrackingTarget {2, true, false}));
}

TEST(TrackingTargetsTest, ClearForgetsAllObjects) {
    TrackingTargets targets;
    targets.Update(SceneWith({1, 2}));

    targets.Clear();

    EXPECT_TRUE(targets.Entries().empty());
    EXPECT_TRUE(targets.Update(SceneWith({1})));
}

TEST(CameraSceneTest, SkipsObjectsWithAnInvalidPose) {
    osi3::GroundTruth ground_truth;
    auto* object = ground_truth.add_moving_object();
    object->mutable_id()->set_value(1);
    object->mutable_base()->mutable_position()->set_x(std::nan(""));
    ground_truth.add_moving_object()->mutable_id()->set_value(2);

    const CameraScene scene = CameraSceneOf(ground_truth);

    ASSERT_EQ(scene.objects.size(), 1U);
    EXPECT_EQ(scene.objects[0].id, 2U);
}

}  // namespace
}  // namespace vecosim::scene
