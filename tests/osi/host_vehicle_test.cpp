// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/host_vehicle.h"

#include <gtest/gtest.h>

namespace vecosim::osi {
namespace {

osi3::GroundTruth GroundTruthWithObjects() {
    osi3::GroundTruth ground_truth;
    ground_truth.add_moving_object()->mutable_id()->set_value(3);
    ground_truth.add_moving_object()->mutable_id()->set_value(7);
    return ground_truth;
}

TEST(HostVehicleTest, FindsTheMovingObjectWithTheHostVehicleId) {
    osi3::GroundTruth ground_truth = GroundTruthWithObjects();
    ground_truth.mutable_host_vehicle_id()->set_value(7);

    const osi3::MovingObject* host = FindHostVehicle(ground_truth);

    ASSERT_NE(host, nullptr);
    EXPECT_EQ(host->id().value(), 7U);
}

TEST(HostVehicleTest, HasNoHostWithoutHostVehicleId) { EXPECT_EQ(FindHostVehicle(GroundTruthWithObjects()), nullptr); }

TEST(HostVehicleTest, HasNoHostIfNoObjectHasTheId) {
    osi3::GroundTruth ground_truth = GroundTruthWithObjects();
    ground_truth.mutable_host_vehicle_id()->set_value(42);

    EXPECT_EQ(FindHostVehicle(ground_truth), nullptr);
}

TEST(HostVehicleTest, ASensorViewHostIdComesBeforeTheGroundTruthOne) {
    osi3::SensorData sensor_data;
    auto* sensor_view = sensor_data.add_sensor_view();
    *sensor_view->mutable_global_ground_truth() = GroundTruthWithObjects();
    sensor_view->mutable_global_ground_truth()->mutable_host_vehicle_id()->set_value(7);
    EXPECT_EQ(FindHostVehicle(sensor_data)->id().value(), 7U);

    // The id of the sensor view wins.
    const std::uint64_t first_id = sensor_view->global_ground_truth().moving_object(0).id().value();
    sensor_view->mutable_host_vehicle_id()->set_value(first_id);
    EXPECT_EQ(FindHostVehicle(sensor_data)->id().value(), first_id);
}

TEST(HostVehicleTest, HostVehicleIdPrefersTheSensorView) {
    osi3::SensorData sensor_data;
    EXPECT_FALSE(HostVehicleId(sensor_data).has_value());
    auto* sensor_view = sensor_data.add_sensor_view();
    EXPECT_FALSE(HostVehicleId(sensor_data).has_value());
    sensor_view->mutable_global_ground_truth()->mutable_host_vehicle_id()->set_value(7);
    EXPECT_EQ(HostVehicleId(sensor_data), 7U);
    sensor_view->mutable_host_vehicle_id()->set_value(0);
    EXPECT_EQ(HostVehicleId(sensor_data), 0U);
}

TEST(HostVehicleTest, ASensorDataWithoutSensorViewHasNoHost) { EXPECT_EQ(FindHostVehicle(osi3::SensorData {}), nullptr); }

}  // namespace
}  // namespace vecosim::osi
