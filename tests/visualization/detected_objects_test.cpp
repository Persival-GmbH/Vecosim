// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/detected_objects.h"

#include <cmath>
#include <limits>
#include <string>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

#include "scene/scene_style.h"

namespace vecosim::visualization {
namespace {

constexpr double kTolerance = 1e-4;
constexpr double kQuarterTurn = glm::half_pi<double>();
constexpr float kMargin = kDetectedObjectBoxMargin;

void SetVector(osi3::Vector3d* vector, const double x, const double y, const double z) {
    vector->set_x(x);
    vector->set_y(y);
    vector->set_z(z);
}

void SetOrientation(osi3::Orientation3d* orientation, const double yaw, const double pitch, const double roll) {
    orientation->set_yaw(yaw);
    orientation->set_pitch(pitch);
    orientation->set_roll(roll);
}

void SetDimension(osi3::Dimension3d* dimension, const double length, const double width, const double height) {
    dimension->set_length(length);
    dimension->set_width(width);
    dimension->set_height(height);
}

glm::dvec3 ToWorld(const glm::mat4& matrix, const glm::dvec3& point) { return {matrix * glm::vec4(glm::vec3(point), 1.0F)}; }

glm::dvec3 Axis(const glm::mat4& box_matrix, const int axis) { return glm::normalize(glm::dvec3(glm::vec3(box_matrix[axis]))); }

void ExpectNear(const glm::dvec3& actual, const glm::dvec3& expected, const std::string& what) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance) << what << " (x)";
    EXPECT_NEAR(actual.y, expected.y, kTolerance) << what << " (y)";
    EXPECT_NEAR(actual.z, expected.z, kTolerance) << what << " (z)";
}

/// A host vehicle (id 1) in the ground truth of the first sensor view, at the origin, with its reference point at the
/// bounding box center.
osi3::MovingObject* AddHost(osi3::SensorData& sensor_data) {
    auto* ground_truth = (sensor_data.sensor_view_size() > 0 ? sensor_data.mutable_sensor_view(0) : sensor_data.add_sensor_view())->mutable_global_ground_truth();
    ground_truth->mutable_host_vehicle_id()->set_value(1);
    auto* host = ground_truth->add_moving_object();
    host->mutable_id()->set_value(1);
    return host;
}

/// A message with a host vehicle at the origin and a virtual sensor mounted at the vehicle reference point.
osi3::SensorData NeutralMessage() {
    osi3::SensorData sensor_data;
    AddHost(sensor_data);
    sensor_data.mutable_mounting_position()->mutable_position();
    return sensor_data;
}

osi3::DetectedMovingObject* AddMovingObject(osi3::SensorData& sensor_data, const double x, const double y, const double z) {
    auto* object = sensor_data.add_moving_object();
    SetVector(object->mutable_base()->mutable_position(), x, y, z);
    SetDimension(object->mutable_base()->mutable_dimension(), 4.0, 2.0, 1.5);
    return object;
}

/// The center of the only box of a message.
glm::dvec3 BoxCenter(const osi3::SensorData& sensor_data) {
    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, {});
    EXPECT_EQ(detected.boxes.size(), 1U);
    return detected.boxes.empty() ? glm::dvec3(std::numeric_limits<double>::quiet_NaN()) : ToWorld(detected.boxes.front().box_matrix, glm::dvec3(0.0));
}

// ---------------------------------------------------------------------------
// Placement: virtual sensor -> mounting -> vehicle reference point (rear axle) -> world
// ---------------------------------------------------------------------------

TEST(DetectedObjectPlacementTest, LeavesThePositionUnchangedWhenEverythingSitsAtTheOrigin) {
    osi3::SensorData sensor_data = NeutralMessage();
    AddMovingObject(sensor_data, 10.0, 2.0, 1.0);

    ExpectNear(BoxCenter(sensor_data), {10.0, 2.0, 1.0}, "nothing to transform");
}

TEST(DetectedObjectPlacementTest, AddsTheVehiclePosition) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetVector(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_base()->mutable_position(), 100.0, -50.0, 5.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {110.0, -50.0, 5.0}, "an object ahead of a displaced vehicle");
}

// The detected objects of another stream are placed on the ground-truth source's host vehicle.
TEST(DetectedObjectPlacementTest, UsesTheGivenHostOfTheGroundTruthSource) {
    osi3::SensorData ground_truth = NeutralMessage();
    osi3::MovingObject* host = ground_truth.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0);
    SetVector(host->mutable_base()->mutable_position(), 100.0, -50.0, 5.0);
    osi3::SensorData sensor_stream;  // its own ground truth would put the host at the origin
    AddHost(sensor_stream);
    sensor_stream.mutable_mounting_position()->mutable_position();
    AddMovingObject(sensor_stream, 10.0, 0.0, 0.0);
    AddMovingObject(sensor_stream, std::numeric_limits<double>::infinity(), 0.0, 0.0);  // not finite: reported

    const DetectedObjects detected = ComposeDetectedObjects(sensor_stream, {}, host, "sensor.out");

    ASSERT_EQ(detected.boxes.size(), 1U);
    ExpectNear(ToWorld(detected.boxes.front().box_matrix, glm::dvec3(0.0)), {110.0, -50.0, 5.0}, "an object ahead of the ground truth's host");
    ASSERT_EQ(detected.problems.size(), 1U);
    EXPECT_EQ(detected.problems[0].source.rfind("sensor.out: ", 0), 0U);
}

TEST(DetectedObjectPlacementTest, AddsTheMountingPosition) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetVector(sensor_data.mutable_mounting_position()->mutable_position(), 2.0, 0.0, 1.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {12.0, 0.0, 1.0}, "a virtual sensor mounted forward and up");
}

TEST(DetectedObjectPlacementTest, TurnsWithTheVehicle) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetOrientation(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    // An object 10 m straight ahead of a vehicle that has turned 90 degrees ends up 10 m to the side.
    ExpectNear(BoxCenter(sensor_data), {0.0, 10.0, 0.0}, "a yawed vehicle");
}

TEST(DetectedObjectPlacementTest, TurnsWithTheMounting) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetOrientation(sensor_data.mutable_mounting_position()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {0.0, 10.0, 0.0}, "a sideways mounted virtual sensor");
}

TEST(DetectedObjectPlacementTest, AppliesTheVehicleRotationOnTopOfTheMountingRotation) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetOrientation(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    SetOrientation(sensor_data.mutable_mounting_position()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    // Two quarter turns in the same direction: the object ends up behind the vehicle.
    ExpectNear(BoxCenter(sensor_data), {-10.0, 0.0, 0.0}, "both rotations compose");
}

// The rear axle offset describes where the vehicle's reference point sits, so it turns with the vehicle and not with
// the mounting.
TEST(DetectedObjectPlacementTest, RotatesTheRearAxleOffsetByTheVehicleAndNotByTheMounting) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetVector(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.5, 0.0,
              0.0);
    SetOrientation(sensor_data.mutable_mounting_position()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 0.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {-1.5, 0.0, 0.0}, "the mounting angle must not move the vehicle reference point");
}

TEST(DetectedObjectPlacementTest, TurnsTheRearAxleOffsetWithTheVehicle) {
    osi3::SensorData sensor_data = NeutralMessage();
    auto* host = sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0);
    SetVector(host->mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.5, 0.0, 0.0);
    SetOrientation(host->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 0.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {0.0, -1.5, 0.0}, "the offset turns with the vehicle");
}

// The detected objects are given in the virtual sensor frame of SensorData.mounting_position, not in the frame of a
// physical sensor whose detections are in the same message.
TEST(DetectedObjectPlacementTest, FollowsTheVirtualMountingAndNotThatOfAPhysicalSensor) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetVector(sensor_data.mutable_mounting_position()->mutable_position(), 1.0, 0.0, 0.5);
    auto* lidar = sensor_data.mutable_feature_data()->add_lidar_sensor();
    lidar->mutable_header()->mutable_sensor_id()->set_value(3);
    SetVector(lidar->mutable_header()->mutable_mounting_position()->mutable_position(), 3.0, 0.0, 2.0);
    SetOrientation(lidar->mutable_header()->mutable_mounting_position()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {11.0, 0.0, 0.5}, "placed by the virtual mounting");
}

TEST(DetectedObjectPlacementTest, UsesTheHostNamedOnlyByTheSensorView) {
    osi3::SensorData sensor_data;
    auto* sensor_view = sensor_data.add_sensor_view();
    sensor_view->mutable_host_vehicle_id()->set_value(4);
    auto* host = sensor_view->mutable_global_ground_truth()->add_moving_object();
    host->mutable_id()->set_value(4);
    SetVector(host->mutable_base()->mutable_position(), 20.0, 5.0, 0.0);
    sensor_data.mutable_mounting_position();
    AddMovingObject(sensor_data, 1.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {21.0, 5.0, 0.0}, "relative to the sensor view's host");
}

TEST(DetectedObjectPlacementTest, UsesTheWorldFrameAsVehicleFrameWithoutHost) {
    osi3::SensorData sensor_data;
    SetVector(sensor_data.mutable_mounting_position()->mutable_position(), 2.0, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 1.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {12.0, 1.0, 0.0}, "neutral host pose");
}

TEST(DetectedObjectPlacementTest, UsesTheVehicleFrameWithoutMountingPosition) {
    osi3::SensorData sensor_data;
    auto* host = AddHost(sensor_data);
    SetVector(host->mutable_base()->mutable_position(), 5.0, 0.0, 0.0);
    SetVector(host->mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.0, 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {14.0, 0.0, 0.0}, "identity mounting at the rear axle");
}

// ---------------------------------------------------------------------------
// Orientation: R_world = R_vehicle * R_mount * R_object
// ---------------------------------------------------------------------------

TEST(DetectedObjectOrientationTest, KeepsTheObjectOrientationWhenNothingElseIsRotated) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetOrientation(AddMovingObject(sensor_data, 0.0, 0.0, 0.0)->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    const glm::mat4 box = ComposeDetectedObjects(sensor_data, {}).boxes.at(0).box_matrix;

    ExpectNear(Axis(box, 0), {0.0, 1.0, 0.0}, "x axis of the object");
    ExpectNear(Axis(box, 2), {0.0, 0.0, 1.0}, "z axis of the object");
}

// Adding the Euler angles of vehicle, mounting and object component-wise is only right for rotations about one axis;
// with roll and pitch the rotations have to be composed as matrices.
TEST(DetectedObjectOrientationTest, ComposesRolledVehiclePitchedMountingAndYawedObjectAsRotations) {
    osi3::SensorData sensor_data = NeutralMessage();
    SetOrientation(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_base()->mutable_orientation(), 0.0, 0.0, kQuarterTurn);
    SetOrientation(sensor_data.mutable_mounting_position()->mutable_orientation(), 0.0, kQuarterTurn, 0.0);
    SetOrientation(AddMovingObject(sensor_data, 0.0, 0.0, 0.0)->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    const glm::mat4 box = ComposeDetectedObjects(sensor_data, {}).boxes.at(0).box_matrix;

    // Rz(90°) turns the object's x axis to y, Ry(90°) keeps y, Rx(90°) turns y up. Adding the angles would give
    // Rz(90°) Ry(90°) Rx(90°) instead, which turns x down.
    ExpectNear(Axis(box, 0), {0.0, 0.0, 1.0}, "x axis of the object");
    ExpectNear(Axis(box, 1), {0.0, -1.0, 0.0}, "y axis of the object");
    ExpectNear(Axis(box, 2), {1.0, 0.0, 0.0}, "z axis of the object");
}

TEST(DetectedObjectOrientationTest, PlacesTheBoxOfAPitchedHostAlongItsPitchedAxes) {
    osi3::SensorData sensor_data = NeutralMessage();
    // Pitched nose down by 90 degrees: the vehicle's x axis points down.
    SetOrientation(sensor_data.mutable_sensor_view(0)->mutable_global_ground_truth()->mutable_moving_object(0)->mutable_base()->mutable_orientation(), 0.0, kQuarterTurn, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    ExpectNear(BoxCenter(sensor_data), {0.0, 0.0, -10.0}, "ahead of a pitched vehicle");
}

// ---------------------------------------------------------------------------
// Box size
// ---------------------------------------------------------------------------

TEST(DetectedObjectBoxTest, IsTheObjectDimensionPlusAMargin) {
    osi3::SensorData sensor_data = NeutralMessage();
    AddMovingObject(sensor_data, 0.0, 0.0, 0.0);

    const glm::mat4 box = ComposeDetectedObjects(sensor_data, {}).boxes.at(0).box_matrix;

    EXPECT_NEAR(glm::length(glm::vec3(box[0])), 4.0F + kMargin, kTolerance);
    EXPECT_NEAR(glm::length(glm::vec3(box[1])), 2.0F + kMargin, kTolerance);
    EXPECT_NEAR(glm::length(glm::vec3(box[2])), 1.5F + kMargin, kTolerance);
}

TEST(DetectedObjectBoxTest, MissingDimensionsAreOneMeter) {
    osi3::BaseStationary base;
    base.mutable_dimension()->set_width(3.0);

    const std::optional<glm::mat4> box = DetectedObjectBoxMatrix(base, glm::mat4(1.0F));

    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(glm::length(glm::vec3((*box)[0])), 1.0F + kMargin, kTolerance);
    EXPECT_NEAR(glm::length(glm::vec3((*box)[1])), 3.0F + kMargin, kTolerance);
    EXPECT_NEAR(glm::length(glm::vec3((*box)[2])), 1.0F + kMargin, kTolerance);
}

TEST(DetectedObjectBoxTest, NonFinitePosesHaveNoBox) {
    osi3::BaseMoving base;
    base.mutable_position()->set_x(std::numeric_limits<double>::quiet_NaN());
    EXPECT_FALSE(DetectedObjectBoxMatrix(base, glm::mat4(1.0F)).has_value());

    base.mutable_position()->set_x(0.0);
    base.mutable_orientation()->set_yaw(std::numeric_limits<double>::infinity());
    EXPECT_FALSE(DetectedObjectBoxMatrix(base, glm::mat4(1.0F)).has_value());

    base.mutable_orientation()->set_yaw(0.0);
    base.mutable_dimension()->set_length(std::numeric_limits<double>::quiet_NaN());
    EXPECT_FALSE(DetectedObjectBoxMatrix(base, glm::mat4(1.0F)).has_value());
}

// ---------------------------------------------------------------------------
// Composition
// ---------------------------------------------------------------------------

TEST(DetectedObjectCompositionTest, DrawsBothKindsInTheirColorsWithOutlines) {
    osi3::SensorData sensor_data = NeutralMessage();
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);
    sensor_data.add_stationary_object()->mutable_base()->mutable_position()->set_x(20.0);
    DetectedObjectOptions options;
    options.stationary.color = glm::vec3(0.0F, 0.0F, 1.0F);

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, options);

    ASSERT_EQ(detected.boxes.size(), 2U);
    EXPECT_EQ(detected.boxes[0].kind, DetectedObjectKind::kMoving);
    EXPECT_EQ(detected.boxes[0].color, glm::vec4(scene::SceneStyle::kDetectedMovingObject, scene::SceneStyle::kDetectedObjectOpacity));
    EXPECT_EQ(detected.boxes[1].kind, DetectedObjectKind::kStationary);
    EXPECT_EQ(detected.boxes[1].color, glm::vec4(0.0F, 0.0F, 1.0F, scene::SceneStyle::kDetectedObjectOpacity));
    EXPECT_EQ(detected.outlines.segments.size(), 2U * 24U) << "12 edges per box";
    EXPECT_EQ(detected.outlines.color, scene::SceneStyle::kDetectedObjectOutline);
    EXPECT_FLOAT_EQ(detected.outlines.half_width, kDetectedObjectOutlineHalfWidth);
    EXPECT_LE(detected.outlines.screen_width_pixels, 0.0F) << "the outline is as wide in the world at any distance";
    EXPECT_TRUE(detected.problems.empty());
}

TEST(DetectedObjectCompositionTest, LeavesOutHiddenKinds) {
    osi3::SensorData sensor_data = NeutralMessage();
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);
    sensor_data.add_stationary_object();
    DetectedObjectOptions options;
    options.moving.visible = false;

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, options);

    ASSERT_EQ(detected.boxes.size(), 1U);
    EXPECT_EQ(detected.boxes[0].kind, DetectedObjectKind::kStationary);
    EXPECT_EQ(detected.outlines.segments.size(), 24U);
}

TEST(DetectedObjectCompositionTest, SkipsNonFiniteObjectsWithAWarningPerKind) {
    osi3::SensorData sensor_data = NeutralMessage();
    AddMovingObject(sensor_data, std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);
    AddMovingObject(sensor_data, 0.0, std::numeric_limits<double>::infinity(), 0.0);

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, {});

    EXPECT_EQ(detected.boxes.size(), 1U);
    ASSERT_EQ(detected.problems.size(), 1U);
    EXPECT_EQ(detected.problems[0].severity, report::Severity::kWarning);
    EXPECT_NE(detected.problems[0].message.find("SensorData.moving_object"), std::string::npos);
    EXPECT_FALSE(detected.problems[0].hint.empty());
}

TEST(DetectedObjectCompositionTest, ReportsProblemsOfHiddenKindsToo) {
    osi3::SensorData sensor_data = NeutralMessage();
    sensor_data.add_stationary_object()->mutable_base()->mutable_position()->set_z(std::numeric_limits<double>::quiet_NaN());
    DetectedObjectOptions options;
    options.stationary.visible = false;

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, options);

    ASSERT_EQ(detected.problems.size(), 1U);
    EXPECT_NE(detected.problems[0].message.find("SensorData.stationary_object"), std::string::npos);
}

TEST(DetectedObjectCompositionTest, InformsAboutAMissingMountingPosition) {
    osi3::SensorData sensor_data;
    AddHost(sensor_data);
    AddMovingObject(sensor_data, 10.0, 0.0, 0.0);

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, {});

    EXPECT_EQ(detected.boxes.size(), 1U);
    ASSERT_EQ(detected.problems.size(), 1U);
    EXPECT_EQ(detected.problems[0].severity, report::Severity::kInfo);
    EXPECT_NE(detected.problems[0].message.find("mounting_position"), std::string::npos);
}

TEST(DetectedObjectCompositionTest, MessagesWithoutDetectedObjectsHaveNothingToReport) {
    osi3::SensorData sensor_data;
    AddHost(sensor_data);

    const DetectedObjects detected = ComposeDetectedObjects(sensor_data, {});

    EXPECT_TRUE(detected.boxes.empty());
    EXPECT_TRUE(detected.outlines.segments.empty());
    EXPECT_TRUE(detected.problems.empty()) << "a missing mounting position does not matter without detected objects";
}

TEST(DetectedObjectCompositionTest, ListsTheKindsOfAMessage) {
    osi3::SensorData sensor_data;
    EXPECT_FALSE(DetectedObjectKindsOf(sensor_data).moving);
    EXPECT_FALSE(DetectedObjectKindsOf(sensor_data).stationary);

    sensor_data.add_stationary_object();
    EXPECT_FALSE(DetectedObjectKindsOf(sensor_data).moving);
    EXPECT_TRUE(DetectedObjectKindsOf(sensor_data).stationary);

    sensor_data.add_moving_object();
    EXPECT_TRUE(DetectedObjectKindsOf(sensor_data).moving);
}

TEST(DetectedObjectStyleTest, BothKindsStartShownInTheirSceneStyleColor) {
    const DetectedObjectOptions options;

    EXPECT_TRUE(options.moving.visible);
    EXPECT_EQ(options.moving.color, scene::SceneStyle::kDetectedMovingObject);
    EXPECT_TRUE(options.stationary.visible);
    EXPECT_EQ(options.stationary.color, scene::SceneStyle::kDetectedStationaryObject);
    EXPECT_EQ(DetectedObjectTitle(DetectedObjectKind::kMoving), "Detected moving objects");
    EXPECT_EQ(DetectedObjectTitle(DetectedObjectKind::kStationary), "Detected stationary objects");
}

}  // namespace
}  // namespace vecosim::visualization
