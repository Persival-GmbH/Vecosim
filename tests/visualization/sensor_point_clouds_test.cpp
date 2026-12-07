// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/sensor_point_clouds.h"

#include <cmath>
#include <cstdint>
#include <string>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

constexpr double kTolerance = 1e-4;
constexpr double kQuarterTurn = glm::half_pi<double>();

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

glm::dvec3 ToWorld(const glm::mat4& matrix, const glm::dvec3& point) { return {matrix * glm::vec4(glm::vec3(point), 1.0F)}; }

void ExpectNear(const glm::dvec3& actual, const glm::dvec3& expected, const std::string& what) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance) << what << " (x)";
    EXPECT_NEAR(actual.y, expected.y, kTolerance) << what << " (y)";
    EXPECT_NEAR(actual.z, expected.z, kTolerance) << what << " (z)";
}

/// A host vehicle (id 1) in the ground truth of the first sensor view.
osi3::MovingObject* AddHost(osi3::SensorData& sensor_data) {
    auto* ground_truth = (sensor_data.sensor_view_size() > 0 ? sensor_data.mutable_sensor_view(0) : sensor_data.add_sensor_view())->mutable_global_ground_truth();
    ground_truth->mutable_host_vehicle_id()->set_value(1);
    auto* host = ground_truth->add_moving_object();
    host->mutable_id()->set_value(1);
    return host;
}

osi3::LidarDetectionData* AddLidar(osi3::SensorData& sensor_data, const std::uint64_t sensor_id) {
    auto* lidar = sensor_data.mutable_feature_data()->add_lidar_sensor();
    lidar->mutable_header()->mutable_sensor_id()->set_value(sensor_id);
    lidar->mutable_header()->mutable_mounting_position()->mutable_position();
    return lidar;
}

osi3::LidarDetection* AddLidarDetection(osi3::LidarDetectionData* lidar, const double distance, const double azimuth, const double elevation) {
    auto* detection = lidar->add_detection();
    detection->mutable_position()->set_distance(distance);
    detection->mutable_position()->set_azimuth(azimuth);
    detection->mutable_position()->set_elevation(elevation);
    return detection;
}

osi3::SensorView* SensorView(osi3::SensorData& sensor_data) { return sensor_data.sensor_view_size() > 0 ? sensor_data.mutable_sensor_view(0) : sensor_data.add_sensor_view(); }

osi3::LidarSensorView* AddLidarView(osi3::SensorData& sensor_data, const std::uint64_t sensor_id) {
    auto* view = SensorView(sensor_data)->add_lidar_sensor_view();
    view->mutable_view_configuration()->mutable_sensor_id()->set_value(sensor_id);
    view->mutable_view_configuration()->mutable_mounting_position()->mutable_position();
    return view;
}

osi3::RadarSensorView* AddRadarView(osi3::SensorData& sensor_data, const std::uint64_t sensor_id) {
    auto* view = SensorView(sensor_data)->add_radar_sensor_view();
    view->mutable_view_configuration()->mutable_sensor_id()->set_value(sensor_id);
    view->mutable_view_configuration()->mutable_mounting_position()->mutable_position();
    return view;
}

// ---------------------------------------------------------------------------
// Placement in the world: sensor -> mounting -> vehicle (rear axle) -> world
// ---------------------------------------------------------------------------

TEST(SensorToWorldMatrixTest, LeavesAReadingUnchangedWhenEverythingSitsAtTheOrigin) {
    const osi3::MovingObject host;
    const osi3::MountingPosition mounting;

    ExpectNear(ToWorld(SensorToWorldMatrix(mounting, &host), {10.0, 2.0, 1.0}), {10.0, 2.0, 1.0}, "nothing to transform");
}

TEST(SensorToWorldMatrixTest, AddsTheVehiclePosition) {
    osi3::MovingObject host;
    SetVector(host.mutable_base()->mutable_position(), 100.0, -50.0, 5.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(osi3::MountingPosition {}, &host), {10.0, 0.0, 0.0}), {110.0, -50.0, 5.0}, "displaced vehicle");
}

TEST(SensorToWorldMatrixTest, AddsTheMountingPosition) {
    osi3::MountingPosition mounting;
    SetVector(mounting.mutable_position(), 2.0, 0.0, 1.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(mounting, nullptr), {10.0, 0.0, 0.0}), {12.0, 0.0, 1.0}, "sensor mounted forward and up");
}

TEST(SensorToWorldMatrixTest, TurnsAReadingWithTheVehicle) {
    osi3::MovingObject host;
    SetOrientation(host.mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(osi3::MountingPosition {}, &host), {10.0, 0.0, 0.0}), {0.0, 10.0, 0.0}, "yawed vehicle");
}

TEST(SensorToWorldMatrixTest, TurnsAReadingWithTheSensorMounting) {
    osi3::MountingPosition mounting;
    SetOrientation(mounting.mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(mounting, nullptr), {10.0, 0.0, 0.0}), {0.0, 10.0, 0.0}, "sideways mounted sensor");
}

TEST(SensorToWorldMatrixTest, AppliesTheVehicleRotationOnTopOfTheMountingRotation) {
    osi3::MovingObject host;
    SetOrientation(host.mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    osi3::MountingPosition mounting;
    SetOrientation(mounting.mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    // Two quarter turns in the same direction: the reading ends up behind the vehicle.
    ExpectNear(ToWorld(SensorToWorldMatrix(mounting, &host), {10.0, 0.0, 0.0}), {-10.0, 0.0, 0.0}, "both rotations compose");
}

TEST(SensorToWorldMatrixTest, RotatesTheRearAxleOffsetByTheVehicleAndNotByTheMounting) {
    osi3::MovingObject host;
    SetVector(host.mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.5, 0.0, 0.0);
    osi3::MountingPosition sideways;
    SetOrientation(sideways.mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(osi3::MountingPosition {}, &host), {0.0, 0.0, 0.0}), {-1.5, 0.0, 0.0}, "straight sensor");
    ExpectNear(ToWorld(SensorToWorldMatrix(sideways, &host), {0.0, 0.0, 0.0}), {-1.5, 0.0, 0.0}, "the mounting angle must not move the vehicle origin");
}

TEST(SensorToWorldMatrixTest, TurnsTheRearAxleOffsetWithTheVehicle) {
    osi3::MovingObject host;
    SetVector(host.mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.5, 0.0, 0.0);
    SetOrientation(host.mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);

    ExpectNear(ToWorld(SensorToWorldMatrix(osi3::MountingPosition {}, &host), {0.0, 0.0, 0.0}), {0.0, -1.5, 0.0}, "the offset turns with the vehicle");
}

TEST(SphericalToCartesianTest, FollowsTheOsiAngleConventions) {
    ExpectNear(SphericalToCartesian(10.0, 0.0, 0.0), {10.0, 0.0, 0.0}, "ahead");
    ExpectNear(SphericalToCartesian(10.0, kQuarterTurn, 0.0), {0.0, 10.0, 0.0}, "left");
    ExpectNear(SphericalToCartesian(10.0, 0.0, kQuarterTurn), {0.0, 0.0, 10.0}, "up");
}

// ---------------------------------------------------------------------------
// Extraction
// ---------------------------------------------------------------------------

TEST(ExtractPointCloudsTest, ReadsLidarDetectionsWithTheirChannels) {
    osi3::SensorData sensor_data;
    auto* lidar = AddLidar(sensor_data, 3);
    auto* first = AddLidarDetection(lidar, 10.0, 0.0, 0.0);
    first->set_intensity(20.0);
    first->set_reflectivity(0.5);
    first->set_radial_velocity(-3.0);
    auto* second = AddLidarDetection(lidar, 5.0, kQuarterTurn, 0.0);
    second->set_intensity(80.0);
    second->set_reflectivity(0.25);
    second->set_radial_velocity(4.0);

    const PointCloudExtraction extraction = ExtractPointClouds(sensor_data);

    ASSERT_EQ(extraction.clouds.size(), 1U);
    const SensorPointCloud& cloud = extraction.clouds.front();
    EXPECT_EQ(cloud.id, (PointCloudId {PointCloudKind::kLidarDetection, 3}));
    ASSERT_EQ(cloud.positions->size(), 2U);
    ExpectNear(glm::dvec3(cloud.positions->at(1)), {0.0, 5.0, 0.0}, "second detection");
    EXPECT_EQ(*cloud.values.at(PointChannel::kIntensity), (std::vector<float> {20.0F, 80.0F}));
    EXPECT_EQ(*cloud.values.at(PointChannel::kReflectivity), (std::vector<float> {0.5F, 0.25F}));
    EXPECT_EQ(*cloud.values.at(PointChannel::kRadialVelocity), (std::vector<float> {-3.0F, 4.0F}));
    EXPECT_DOUBLE_EQ(cloud.extents.at(PointChannel::kIntensity).minimum, 20.0);
    EXPECT_DOUBLE_EQ(cloud.extents.at(PointChannel::kIntensity).maximum, 80.0);
    EXPECT_TRUE(extraction.problems.empty());
}

TEST(ExtractPointCloudsTest, KeepsObjectIdsExactlyAndMapsThemToDistinctColors) {
    osi3::SensorData sensor_data;
    auto* lidar = AddLidar(sensor_data, 0);
    // Above 2^53, where a double can no longer hold every integer.
    constexpr std::uint64_t kLargeId = (std::uint64_t {1} << 60U) + 1U;
    AddLidarDetection(lidar, 1.0, 0.0, 0.0)->mutable_object_id()->set_value(kLargeId);
    AddLidarDetection(lidar, 1.0, 0.0, 0.0)->mutable_object_id()->set_value(41);

    const SensorPointCloud cloud = ExtractPointClouds(sensor_data).clouds.at(0);

    EXPECT_EQ(cloud.object_ids, (std::vector<std::uint64_t> {kLargeId, 41}));
    EXPECT_EQ(*cloud.values.at(PointChannel::kObjectId), (std::vector<float> {static_cast<float>(kLargeId % 40), 1.0F}));
}

TEST(ExtractPointCloudsTest, PlacesDetectionsRelativeToTheHostVehicle) {
    osi3::SensorData sensor_data;
    auto* host = AddHost(sensor_data);
    SetVector(host->mutable_base()->mutable_position(), 100.0, 0.0, 0.0);
    SetVector(host->mutable_vehicle_attributes()->mutable_bbcenter_to_rear(), -1.0, 0.0, 0.0);
    auto* lidar = AddLidar(sensor_data, 0);
    SetVector(lidar->mutable_header()->mutable_mounting_position()->mutable_position(), 2.0, 0.0, 1.5);
    AddLidarDetection(lidar, 10.0, 0.0, 0.0);

    const SensorPointCloud cloud = ExtractPointClouds(sensor_data).clouds.at(0);

    // Rear axle at 99, sensor 2 m ahead of it and 1.5 m up, detection 10 m ahead of the sensor.
    ExpectNear(ToWorld(cloud.sensor_to_world, glm::dvec3(cloud.positions->at(0))), {111.0, 0.0, 1.5}, "detection in the world");
}

TEST(ExtractPointCloudsTest, ReadsRadarDetections) {
    osi3::SensorData sensor_data;
    auto* radar = sensor_data.mutable_feature_data()->add_radar_sensor();
    radar->mutable_header()->mutable_sensor_id()->set_value(5);
    auto* detection = radar->add_detection();
    detection->mutable_position()->set_distance(20.0);
    detection->set_rcs(-7.0);
    detection->set_radial_velocity(2.0);
    detection->mutable_object_id()->set_value(3);

    const SensorPointCloud cloud = ExtractPointClouds(sensor_data).clouds.at(0);

    EXPECT_EQ(cloud.id, (PointCloudId {PointCloudKind::kRadarDetection, 5}));
    ExpectNear(glm::dvec3(cloud.positions->at(0)), {20.0, 0.0, 0.0}, "radar detection");
    EXPECT_EQ(*cloud.values.at(PointChannel::kRcs), std::vector<float> {-7.0F});
    EXPECT_EQ(*cloud.values.at(PointChannel::kRadialVelocity), std::vector<float> {2.0F});
    EXPECT_EQ(cloud.object_ids, std::vector<std::uint64_t> {3});
}

TEST(ExtractPointCloudsTest, PlacesLidarReflectionsAlongTheirDirections) {
    osi3::SensorData sensor_data;
    auto* view = AddLidarView(sensor_data, 2);
    SetVector(view->mutable_view_configuration()->add_directions(), 0.0, 1.0, 0.0);
    auto* reflection = view->add_reflection();
    reflection->set_time_of_flight(2.0 * 30.0 / kSpeedOfLight);  // 30 m
    reflection->set_signal_strength(-40.0);
    reflection->set_doppler_shift(2.0e6);
    reflection->mutable_object_id()->set_value(9);

    const PointCloudExtraction extraction = ExtractPointClouds(sensor_data);

    ASSERT_EQ(extraction.clouds.size(), 1U);
    const SensorPointCloud& cloud = extraction.clouds.front();
    EXPECT_EQ(cloud.id, (PointCloudId {PointCloudKind::kLidarReflection, 2}));
    ExpectNear(glm::dvec3(cloud.positions->at(0)), {0.0, 30.0, 0.0}, "reflection");
    EXPECT_FLOAT_EQ(cloud.values.at(PointChannel::kSignalStrength)->at(0), -40.0F);
    EXPECT_NEAR(cloud.values.at(PointChannel::kTimeOfFlight)->at(0), 2.0 * 30.0 / kSpeedOfLight * 1e9, 1e-3);  // nanoseconds
    EXPECT_FLOAT_EQ(cloud.values.at(PointChannel::kDopplerShift)->at(0), 2.0F);                                // MHz
    EXPECT_EQ(cloud.object_ids, std::vector<std::uint64_t> {9});
    EXPECT_TRUE(extraction.problems.empty());
}

TEST(ExtractPointCloudsTest, ReportsLidarReflectionsWithoutMatchingDirections) {
    osi3::SensorData sensor_data;
    auto* view = AddLidarView(sensor_data, 2);
    view->add_reflection();
    view->add_reflection();
    SetVector(view->mutable_view_configuration()->add_directions(), 1.0, 0.0, 0.0);

    const PointCloudExtraction first = ExtractPointClouds(sensor_data);
    const PointCloudExtraction second = ExtractPointClouds(sensor_data);

    ASSERT_EQ(first.clouds.size(), 1U);
    EXPECT_TRUE(first.clouds.front().positions->empty());
    ASSERT_EQ(first.problems.size(), 1U);
    EXPECT_EQ(first.problems.front().severity, report::Severity::kWarning);
    EXPECT_EQ(first.problems.front().source, "Lidar reflection 2");
    EXPECT_NE(first.problems.front().message.find("view_configuration.directions"), std::string::npos);
    EXPECT_FALSE(first.problems.front().hint.empty());
    // Identical for every frame, so that the Reporter counts the repeats instead of reporting each.
    EXPECT_EQ(second.problems.front().message, first.problems.front().message);
}

TEST(ExtractPointCloudsTest, AViewWithDirectionsButNoReflectionsIsNoProblem) {
    osi3::SensorData sensor_data;
    auto* view = AddLidarView(sensor_data, 2);
    SetVector(view->mutable_view_configuration()->add_directions(), 1.0, 0.0, 0.0);

    EXPECT_TRUE(ExtractPointClouds(sensor_data).problems.empty());
}

TEST(ExtractPointCloudsTest, SkipsAndReportsIncompleteViewsWithReflections) {
    osi3::SensorData sensor_data;
    SensorView(sensor_data)->add_lidar_sensor_view()->add_reflection();
    auto* radar = SensorView(sensor_data)->add_radar_sensor_view();
    radar->mutable_view_configuration()->mutable_sensor_id()->set_value(1);  // no mounting position
    radar->add_reflection();
    SensorView(sensor_data)->add_lidar_sensor_view();  // empty: no problem

    const PointCloudExtraction extraction = ExtractPointClouds(sensor_data);

    EXPECT_TRUE(extraction.clouds.empty());
    ASSERT_EQ(extraction.problems.size(), 2U);
    EXPECT_NE(extraction.problems.at(0).message.find("LidarSensorView"), std::string::npos);
    EXPECT_NE(extraction.problems.at(1).message.find("RadarSensorView"), std::string::npos);
    EXPECT_NE(extraction.problems.at(0).hint.find("sensor_id and mounting_position"), std::string::npos);
}

TEST(ExtractPointCloudsTest, PlacesRadarReflectionsByTheirSourceAngles) {
    osi3::SensorData sensor_data;
    auto* view = AddRadarView(sensor_data, 4);
    auto* reflection = view->add_reflection();
    reflection->set_time_of_flight(2.0 * 50.0 / kSpeedOfLight);
    reflection->set_source_horizontal_angle(kQuarterTurn);
    reflection->set_doppler_shift(3000.0);

    const SensorPointCloud cloud = ExtractPointClouds(sensor_data).clouds.at(0);

    EXPECT_EQ(cloud.id, (PointCloudId {PointCloudKind::kRadarReflection, 4}));
    ExpectNear(glm::dvec3(cloud.positions->at(0)), {0.0, 50.0, 0.0}, "radar reflection");
    EXPECT_FLOAT_EQ(cloud.values.at(PointChannel::kDopplerShift)->at(0), 3.0F);  // kHz
    EXPECT_TRUE(cloud.object_ids.empty());
}

TEST(ExtractPointCloudsTest, SortsTheCloudsByKindAndSensorId) {
    osi3::SensorData sensor_data;
    AddRadarView(sensor_data, 1)->add_reflection();
    AddLidar(sensor_data, 7);
    AddLidar(sensor_data, 2);
    sensor_data.mutable_feature_data()->add_radar_sensor()->mutable_header()->mutable_sensor_id()->set_value(0);

    const PointCloudExtraction extraction = ExtractPointClouds(sensor_data);

    ASSERT_EQ(extraction.clouds.size(), 4U);
    EXPECT_EQ(extraction.clouds.at(0).id, (PointCloudId {PointCloudKind::kLidarDetection, 2}));
    EXPECT_EQ(extraction.clouds.at(1).id, (PointCloudId {PointCloudKind::kLidarDetection, 7}));
    EXPECT_EQ(extraction.clouds.at(2).id, (PointCloudId {PointCloudKind::kRadarDetection, 0}));
    EXPECT_EQ(extraction.clouds.at(3).id, (PointCloudId {PointCloudKind::kRadarReflection, 1}));
}

TEST(ExtractPointCloudsTest, ReportsSensorsThatShareAnId) {
    osi3::SensorData sensor_data;
    AddLidar(sensor_data, 4);
    AddLidar(sensor_data, 4);
    AddLidar(sensor_data, 4);
    AddLidar(sensor_data, 5);

    const PointCloudExtraction extraction = ExtractPointClouds(sensor_data);

    EXPECT_EQ(extraction.clouds.size(), 4U);
    ASSERT_EQ(extraction.problems.size(), 1U);
    EXPECT_EQ(extraction.problems.front().source, "Lidar detection 4");
}

TEST(PointCloudIdsOfTest, ListsReflectionsOnlyOnceTheyArrive) {
    osi3::SensorData sensor_data;
    AddLidar(sensor_data, 1);
    AddLidar(sensor_data, 1);  // the same sensor twice is listed once
    AddLidarView(sensor_data, 3);
    AddRadarView(sensor_data, 4);

    EXPECT_EQ(PointCloudIdsOf(sensor_data), (std::vector<PointCloudId> {{PointCloudKind::kLidarDetection, 1}}));

    SensorView(sensor_data)->mutable_lidar_sensor_view(0)->add_reflection();
    SensorView(sensor_data)->mutable_radar_sensor_view(0)->add_reflection();
    SensorView(sensor_data)->add_radar_sensor_view()->add_reflection();  // invalid

    EXPECT_EQ(PointCloudIdsOf(sensor_data),
              (std::vector<PointCloudId> {{PointCloudKind::kLidarDetection, 1}, {PointCloudKind::kLidarReflection, 3}, {PointCloudKind::kRadarReflection, 4}}));
}

TEST(HasCameraSensorViewsTest, LooksAtTheFirstSensorView) {
    osi3::SensorData sensor_data;
    EXPECT_FALSE(HasCameraSensorViews(sensor_data));
    sensor_data.add_sensor_view()->add_camera_sensor_view();
    EXPECT_TRUE(HasCameraSensorViews(sensor_data));
}

// ---------------------------------------------------------------------------
// Value ranges
// ---------------------------------------------------------------------------

TEST(ChannelExtentTest, IgnoresValuesThatAreNotFinite) {
    ChannelExtent extent;
    EXPECT_TRUE(extent.IsEmpty());
    extent.Include(std::nan(""));
    extent.Include(INFINITY);
    EXPECT_TRUE(extent.IsEmpty());
    extent.Include(2.0);
    extent.Include(-1.0);
    EXPECT_DOUBLE_EQ(extent.minimum, -1.0);
    EXPECT_DOUBLE_EQ(extent.maximum, 2.0);
}

TEST(EffectiveRangeTest, FillsAutoBoundsFromTheMessage) {
    ChannelExtent extent;
    extent.Include(1.0);
    extent.Include(9.0);

    const ValueRange automatic = EffectiveRange(extent, RangeSetting {});
    const ValueRange user_minimum = EffectiveRange(extent, RangeSetting {5.0, std::nullopt});

    EXPECT_DOUBLE_EQ(automatic.minimum, 1.0);
    EXPECT_DOUBLE_EQ(automatic.maximum, 9.0);
    EXPECT_DOUBLE_EQ(user_minimum.minimum, 5.0);
    EXPECT_DOUBLE_EQ(user_minimum.maximum, 9.0);
    EXPECT_DOUBLE_EQ(EffectiveRange(ChannelExtent {}, RangeSetting {}).maximum, 0.0);
}

TEST(MapToColormapTest, MapsTheRangeToZeroAndOne) {
    const ColormapMapping mapping = MapToColormap(ValueRange {10.0, 30.0});

    EXPECT_NEAR(10.0F * mapping.scale + mapping.offset, 0.0F, 1e-6F);
    EXPECT_NEAR(20.0F * mapping.scale + mapping.offset, 0.5F, 1e-6F);
    EXPECT_NEAR(30.0F * mapping.scale + mapping.offset, 1.0F, 1e-6F);
}

TEST(MapToColormapTest, MapsAnEmptyRangeToTheMiddleInsteadOfDividingByZero) {
    for (const ValueRange range : {ValueRange {4.0, 4.0}, ValueRange {5.0, 1.0}, ValueRange {0.0, INFINITY}}) {
        const ColormapMapping mapping = MapToColormap(range);
        EXPECT_EQ(mapping.scale, 0.0F);
        EXPECT_EQ(mapping.offset, 0.5F);
    }
}

// ---------------------------------------------------------------------------
// Several streams

// The sensors of another stream are mounted on the host vehicle of the ground-truth source, not on the message's own.
TEST(SensorPointCloudsTest, PlacesTheSensorsOfAStreamOnTheGivenHost) {
    osi3::SensorData ground_truth;
    osi3::MovingObject* host = AddHost(ground_truth);
    SetVector(host->mutable_base()->mutable_position(), 100.0, 50.0, 0.0);
    SetOrientation(host->mutable_base()->mutable_orientation(), kQuarterTurn, 0.0, 0.0);
    osi3::SensorData lidar_stream;  // no ground truth of its own
    auto* lidar = AddLidar(lidar_stream, 0);
    SetVector(lidar->mutable_header()->mutable_mounting_position()->mutable_position(), 2.0, 0.0, 1.0);
    AddLidarDetection(lidar, 10.0, 0.0, 0.0);

    const PointCloudExtraction extraction = ExtractPointClouds(lidar_stream, host, "lidar.OSMPSensorDataOut");

    ASSERT_EQ(extraction.clouds.size(), 1U);
    const SensorPointCloud& cloud = extraction.clouds.front();
    EXPECT_EQ(cloud.id, (PointCloudId {PointCloudKind::kLidarDetection, 0, "lidar.OSMPSensorDataOut"}));
    // The host faces +y: 2 m mounting offset plus 10 m distance ahead of it.
    ExpectNear(ToWorld(cloud.sensor_to_world, glm::dvec3(cloud.positions->at(0))), {100.0, 62.0, 1.0}, "detection on the host");
}

TEST(SensorPointCloudsTest, SensorsWithTheSameIdInTwoStreamsDoNotCollide) {
    osi3::SensorData message;
    AddLidar(message, 0);

    const auto first = PointCloudIdsOf(message, "a.out");
    const auto second = PointCloudIdsOf(message, "b.out");

    ASSERT_EQ(first.size(), 1U);
    ASSERT_EQ(second.size(), 1U);
    EXPECT_NE(first[0], second[0]);
    EXPECT_LT(first[0], second[0]);
    // Traces and TCP connections keep their IDs without stream.
    EXPECT_EQ(PointCloudIdsOf(message).at(0), (PointCloudId {PointCloudKind::kLidarDetection, 0}));
    EXPECT_TRUE(PointCloudIdsOf(message).at(0).stream.empty());
}

TEST(SensorPointCloudsTest, ProblemsOfAStreamNameTheStream) {
    osi3::SensorData message;
    AddLidar(message, 2);
    AddLidar(message, 2);

    const PointCloudExtraction extraction = ExtractPointClouds(message, nullptr, "lidar.out");

    ASSERT_EQ(extraction.problems.size(), 1U);
    EXPECT_EQ(extraction.problems[0].source, "lidar.out: Lidar detection 2");
}

TEST(PointCloudIdTest, OrdersByStreamFirst) {
    EXPECT_LT((PointCloudId {PointCloudKind::kRadarReflection, 9}), (PointCloudId {PointCloudKind::kLidarDetection, 0, "a"}));
    EXPECT_LT((PointCloudId {PointCloudKind::kRadarDetection, 0, "a"}), (PointCloudId {PointCloudKind::kLidarDetection, 0, "b"}));
}

}  // namespace
}  // namespace vecosim::visualization
