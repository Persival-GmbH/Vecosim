// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_overlays.h"

#include <algorithm>
#include <string>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

#include "scene/scene_style.h"
#include "visualization/scene_composer.h"

namespace vecosim::visualization {
namespace {

constexpr float kTolerance = 1e-4F;
constexpr std::uint64_t kHostId = 7;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

osi3::GroundTruth& GroundTruth(osi3::SensorData& sensor_data) { return *sensor_data.add_sensor_view()->mutable_global_ground_truth(); }

osi3::MovingObject* AddVehicle(osi3::GroundTruth& ground_truth, const std::uint64_t id, const glm::vec3& position, const float yaw) {
    auto* object = ground_truth.add_moving_object();
    object->mutable_id()->set_value(id);
    auto* base = object->mutable_base();
    base->mutable_position()->set_x(position.x);
    base->mutable_position()->set_y(position.y);
    base->mutable_position()->set_z(position.z);
    base->mutable_orientation()->set_yaw(yaw);
    base->mutable_dimension()->set_length(4.0);
    base->mutable_dimension()->set_width(2.0);
    base->mutable_dimension()->set_height(1.5);
    auto* to_rear = object->mutable_vehicle_attributes()->mutable_bbcenter_to_rear();
    to_rear->set_x(-1.5);
    to_rear->set_z(-0.4);
    return object;
}

const SceneLabel* FindLabel(const SceneOverlays& overlays, const std::string& text) {
    const auto it = std::find_if(overlays.labels.begin(), overlays.labels.end(), [&text](const SceneLabel& label) { return label.text == text; });
    return it == overlays.labels.end() ? nullptr : &*it;
}

const CoordinateFrame* FindFrame(const SceneOverlays& overlays, const std::string& name) {
    const auto it = std::find_if(overlays.coordinate_frames.begin(), overlays.coordinate_frames.end(), [&name](const CoordinateFrame& frame) { return frame.name == name; });
    return it == overlays.coordinate_frames.end() ? nullptr : &*it;
}

SceneVisibility NothingVisible() {
    SceneVisibility visibility;
    visibility.coordinate_systems = false;
    return visibility;
}

TEST(ComposeOverlaysTest, IsEmptyWithoutGroundTruth) {
    const SceneOverlays overlays = ComposeOverlays(osi3::SensorData(), SceneVisibility {});

    EXPECT_TRUE(overlays.lines.empty());
    EXPECT_TRUE(overlays.coordinate_frames.empty());
    EXPECT_TRUE(overlays.labels.empty());
}

TEST(ComposeOverlaysTest, ShowsTheWorldCoordinateSystemByDefault) {
    osi3::SensorData sensor_data;
    GroundTruth(sensor_data);

    const SceneOverlays overlays = ComposeOverlays(sensor_data, SceneVisibility {});

    ASSERT_EQ(overlays.coordinate_frames.size(), 1U);
    EXPECT_EQ(overlays.coordinate_frames[0].name, "World");
    EXPECT_FLOAT_EQ(overlays.coordinate_frames[0].scale, 1.0F);
    ExpectNear(overlays.coordinate_frames[0].position, glm::vec3(0.0F));
    ASSERT_NE(FindLabel(overlays, "World"), nullptr);
}

TEST(ComposeOverlaysTest, HidesCoordinateSystemsWhenSwitchedOff) {
    osi3::SensorData sensor_data;
    AddVehicle(GroundTruth(sensor_data), kHostId, glm::vec3(0.0F), 0.0F);
    sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_host_vehicle_id()->set_value(kHostId);

    const SceneOverlays overlays = ComposeOverlays(sensor_data, NothingVisible());

    EXPECT_TRUE(overlays.coordinate_frames.empty());
    EXPECT_TRUE(overlays.labels.empty());
}

TEST(ComposeOverlaysTest, PlacesTheHostVehicleCoordinateSystemAtTheRearAxle) {
    osi3::SensorData sensor_data;
    auto& ground_truth = GroundTruth(sensor_data);
    AddVehicle(ground_truth, 3, glm::vec3(50.0F, 0.0F, 0.0F), 0.0F);
    AddVehicle(ground_truth, kHostId, glm::vec3(10.0F, 5.0F, 0.75F), glm::half_pi<float>());
    ground_truth.mutable_host_vehicle_id()->set_value(kHostId);

    const SceneOverlays overlays = ComposeOverlays(sensor_data, SceneVisibility {});

    const CoordinateFrame* ego = FindFrame(overlays, "Ego moving object");
    ASSERT_NE(ego, nullptr);
    // Facing +y, the rear axle 1.5 m behind the center lies at -y.
    ExpectNear(ego->position, glm::vec3(10.0F, 3.5F, 0.35F));
    ExpectNear(ego->rotation * glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(0.0F, 1.0F, 0.0F));
    EXPECT_FLOAT_EQ(ego->scale, 0.25F);
    ASSERT_NE(FindLabel(overlays, "Ego moving object"), nullptr);
    ExpectNear(FindLabel(overlays, "Ego moving object")->anchor, ego->position);
}

TEST(ComposeOverlaysTest, NoHostVehicleFrameWithoutAMatchingHostVehicle) {
    osi3::SensorData sensor_data;
    auto& ground_truth = GroundTruth(sensor_data);
    AddVehicle(ground_truth, 3, glm::vec3(0.0F), 0.0F);
    ground_truth.mutable_host_vehicle_id()->set_value(kHostId);

    const SceneOverlays overlays = ComposeOverlays(sensor_data, SceneVisibility {});

    EXPECT_EQ(FindFrame(overlays, "Ego moving object"), nullptr);
    EXPECT_EQ(overlays.coordinate_frames.size(), 1U);
}

TEST(ComposeOverlaysTest, ShowsTheMountedSensorsWithTheirNames) {
    osi3::SensorData sensor_data;
    auto& ground_truth = GroundTruth(sensor_data);
    AddVehicle(ground_truth, kHostId, glm::vec3(0.0F), 0.0F);
    ground_truth.mutable_host_vehicle_id()->set_value(kHostId);
    auto* lidar = sensor_data.mutable_feature_data()->add_lidar_sensor()->mutable_header();
    lidar->mutable_sensor_id()->set_value(2);
    lidar->mutable_mounting_position()->mutable_position()->set_x(2.0);
    lidar->mutable_mounting_position()->mutable_position()->set_z(1.5);
    sensor_data.mutable_feature_data()->add_radar_sensor()->mutable_header()->mutable_sensor_id()->set_value(5);
    sensor_data.mutable_sensor_view(0)->add_camera_sensor_view()->mutable_view_configuration()->mutable_sensor_id()->set_value(9);

    const SceneOverlays overlays = ComposeOverlays(sensor_data, SceneVisibility {});

    ASSERT_NE(FindFrame(overlays, "Lidar 2"), nullptr);
    ASSERT_NE(FindFrame(overlays, "Radar 5"), nullptr);
    ASSERT_NE(FindFrame(overlays, "Camera 9"), nullptr);
    // Mount (2, 0, 1.5) from the rear axle at (-1.5, 0, -0.4) relative to the center.
    ExpectNear(FindFrame(overlays, "Lidar 2")->position, glm::vec3(0.5F, 0.0F, 1.1F));
    EXPECT_FLOAT_EQ(FindFrame(overlays, "Lidar 2")->scale, 0.25F);
    ASSERT_NE(FindLabel(overlays, "Lidar 2"), nullptr);
}

TEST(CollectSensorMountsTest, KeepsTheFirstSensorOfAnIdAndOrdersById) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_feature_data()->add_lidar_sensor()->mutable_header()->mutable_sensor_id()->set_value(4);
    sensor_data.mutable_feature_data()->add_radar_sensor()->mutable_header()->mutable_sensor_id()->set_value(4);
    sensor_data.mutable_feature_data()->add_radar_sensor()->mutable_header()->mutable_sensor_id()->set_value(1);

    const auto mounts = CollectSensorMounts(sensor_data);

    ASSERT_EQ(mounts.size(), 2U);
    EXPECT_EQ(mounts.begin()->first, 1);
    EXPECT_EQ(mounts.at(4).type, MountedSensorType::kLidar);
}

TEST(SensorFrameTest, RotatesTheMountWithTheVehicle) {
    osi3::GroundTruth ground_truth;
    const osi3::MovingObject& vehicle = *AddVehicle(ground_truth, kHostId, glm::vec3(10.0F, 0.0F, 0.0F), glm::half_pi<float>());
    osi3::MountingPosition mount;
    mount.mutable_position()->set_x(1.0);
    mount.mutable_orientation()->set_yaw(0.1);
    mount.mutable_orientation()->set_pitch(0.2);
    mount.mutable_orientation()->set_roll(0.3);

    const CoordinateFrame frame = SensorFrame(mount, vehicle);

    // R * (1, 0, 0) + (10, 0, 0) + R * (-1.5, 0, -0.4) with R a quarter turn about z.
    ExpectNear(frame.position, glm::vec3(10.0F, -0.5F, -0.4F));
    // The mount rotation applies in the vehicle frame: world = R_vehicle * R_mount.
    const glm::mat3 vehicle_rotation(PoseMatrix(glm::vec3(0.0F), glm::vec3(0.0F, 0.0F, glm::half_pi<float>())));
    const glm::mat3 mount_rotation(PoseMatrix(glm::vec3(0.0F), glm::vec3(0.3F, 0.2F, 0.1F)));
    for (const glm::vec3& axis : {glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(0.0F, 1.0F, 0.0F), glm::vec3(0.0F, 0.0F, 1.0F)}) {
        ExpectNear(frame.rotation * axis, vehicle_rotation * (mount_rotation * axis));
    }
}

TEST(SensorFrameTest, ComposesMountAndVehicleRotationsWithPitchAndRoll) {
    // A vehicle pitched nose down by 90 degrees and a sensor yawed left by 90 degrees on it: the sensor's x axis
    // points to the vehicle's left, which stays the world's +y; its z axis is the vehicle's z axis, now pointing
    // forward (+x). Adding the angles per angle would give yaw 90 and pitch 90 instead, with x pointing down.
    osi3::GroundTruth ground_truth;
    osi3::MovingObject& vehicle = *AddVehicle(ground_truth, kHostId, glm::vec3(0.0F), 0.0F);
    vehicle.mutable_base()->mutable_orientation()->set_pitch(glm::half_pi<double>());
    osi3::MountingPosition mount;
    mount.mutable_orientation()->set_yaw(glm::half_pi<double>());

    const CoordinateFrame frame = SensorFrame(mount, vehicle);

    ExpectNear(frame.rotation * glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(0.0F, 1.0F, 0.0F));
    ExpectNear(frame.rotation * glm::vec3(0.0F, 0.0F, 1.0F), glm::vec3(1.0F, 0.0F, 0.0F));
}

TEST(SensorNameTest, NamesTheSensorTypeAndId) {
    EXPECT_EQ(SensorName(MountedSensorType::kLidar, 3), "Lidar 3");
    EXPECT_EQ(SensorName(MountedSensorType::kRadar, 0), "Radar 0");
    EXPECT_EQ(SensorName(MountedSensorType::kCamera, 12), "Camera 12");
}

TEST(ShortInformationTextTest, ShowsIdAndSpeedInKilometersPerHour) {
    osi3::MovingObject object;
    object.mutable_id()->set_value(42);
    object.mutable_base()->mutable_velocity()->set_x(3.0);
    object.mutable_base()->mutable_velocity()->set_y(4.0);

    EXPECT_EQ(ShortInformationText(object), "ID : 42 /  18.00 km/h");
}

TEST(ComposeOverlaysTest, ShortInformationNeedsMovingObjects) {
    osi3::SensorData sensor_data;
    AddVehicle(GroundTruth(sensor_data), 3, glm::vec3(10.0F, 0.0F, 0.75F), 0.0F);
    SceneVisibility visibility = NothingVisible();
    visibility.short_information = true;

    const SceneOverlays shown = ComposeOverlays(sensor_data, visibility);
    visibility.moving_objects = false;
    const SceneOverlays hidden = ComposeOverlays(sensor_data, visibility);

    ASSERT_EQ(shown.labels.size(), 1U);
    EXPECT_EQ(shown.labels[0].text, "ID : 3 /  0.00 km/h");
    ExpectNear(shown.labels[0].anchor, glm::vec3(10.0F, 0.0F, 2.25F));
    ASSERT_EQ(shown.lines.size(), 1U);
    ASSERT_EQ(shown.lines[0].segments.size(), 2U);
    ExpectNear(shown.lines[0].segments[0], glm::vec3(10.0F, 0.0F, 0.75F));
    ExpectNear(shown.lines[0].segments[1], glm::vec3(10.0F, 0.0F, 2.25F));
    EXPECT_EQ(shown.lines[0].color, scene::SceneStyle::kInformationLine);
    EXPECT_GT(shown.lines[0].screen_width_pixels, 0.0F);
    EXPECT_TRUE(hidden.labels.empty());
    EXPECT_TRUE(hidden.lines.empty());
}

TEST(ComposeOverlaysTest, BoundingBoxesOfTheShownObjects) {
    osi3::SensorData sensor_data;
    auto& ground_truth = GroundTruth(sensor_data);
    AddVehicle(ground_truth, 3, glm::vec3(10.0F, 0.0F, 0.75F), 0.0F);
    auto* stationary = ground_truth.add_stationary_object();
    stationary->mutable_base()->mutable_dimension()->set_length(1.0);
    stationary->mutable_base()->mutable_dimension()->set_width(1.0);
    stationary->mutable_base()->mutable_dimension()->set_height(1.0);
    SceneVisibility visibility = NothingVisible();
    visibility.bounding_boxes = true;

    const SceneOverlays both = ComposeOverlays(sensor_data, visibility);
    visibility.stationary_objects = false;
    const SceneOverlays moving_only = ComposeOverlays(sensor_data, visibility);
    visibility.bounding_boxes = false;
    const SceneOverlays none = ComposeOverlays(sensor_data, visibility);

    ASSERT_EQ(both.lines.size(), 2U);
    EXPECT_EQ(both.lines[0].segments.size(), 24U);
    EXPECT_EQ(both.lines[0].color, scene::SceneStyle::kBoundingBoxWireframe);
    EXPECT_FLOAT_EQ(both.lines[0].screen_width_pixels, 1.5F);
    ExpectNear(both.lines[0].screen_width_anchor, glm::vec3(10.0F, 0.0F, 0.75F));
    EXPECT_EQ(moving_only.lines.size(), 1U);
    EXPECT_TRUE(none.lines.empty());
}

TEST(ComposeOverlaysTest, LaneCenterlinesAsOneLineSet) {
    osi3::SensorData sensor_data;
    auto& ground_truth = GroundTruth(sensor_data);
    for (int lane_index = 0; lane_index < 2; ++lane_index) {
        auto* centerline = ground_truth.add_lane()->mutable_classification()->mutable_centerline();
        for (int i = 0; i < 3; ++i) {
            auto* point = centerline->Add();
            point->set_x(i);
            point->set_y(lane_index * 3.5);
        }
    }
    SceneVisibility visibility = NothingVisible();
    visibility.lanes = true;

    const SceneOverlays overlays = ComposeOverlays(sensor_data, visibility);

    ASSERT_EQ(overlays.lines.size(), 1U);
    EXPECT_EQ(overlays.lines[0].segments.size(), 8U);  // 2 lanes, 2 segments each
    EXPECT_FLOAT_EQ(overlays.lines[0].half_width, 0.01F);
    EXPECT_EQ(overlays.lines[0].color, scene::SceneStyle::kLaneCenterline);
    ExpectNear(overlays.lines[0].segments[7], glm::vec3(2.0F, 3.5F, 0.0F));
}

TEST(CoordinateFrameMatrixTest, MapsTheModelAxesOntoTheOsiAxesOfThePose) {
    CoordinateFrame frame;
    frame.position = glm::vec3(1.0F, 2.0F, 3.0F);
    frame.rotation = glm::mat3(PoseMatrix(glm::vec3(0.0F), glm::vec3(0.0F, 0.0F, glm::half_pi<float>())));
    frame.scale = 0.25F;
    const glm::mat4 matrix = CoordinateFrameMatrix(frame);

    // The model's x axis (+x), y axis (-z) and z axis (+y), each 1 m long.
    ExpectNear(glm::vec3(matrix * glm::vec4(1.0F, 0.0F, 0.0F, 1.0F)), glm::vec3(1.0F, 2.25F, 3.0F));
    ExpectNear(glm::vec3(matrix * glm::vec4(0.0F, 0.0F, -1.0F, 1.0F)), glm::vec3(0.75F, 2.0F, 3.0F));
    ExpectNear(glm::vec3(matrix * glm::vec4(0.0F, 1.0F, 0.0F, 1.0F)), glm::vec3(1.0F, 2.0F, 3.25F));
}

}  // namespace
}  // namespace vecosim::visualization
