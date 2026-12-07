// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/host_vehicle.h"

#include <cstdint>

namespace vecosim::osi {

namespace {

const osi3::MovingObject* FindMovingObject(const osi3::GroundTruth& ground_truth, const std::uint64_t id) {
    for (const auto& object : ground_truth.moving_object()) {
        if (object.id().value() == id) {
            return &object;
        }
    }
    return nullptr;
}

}  // namespace

const osi3::MovingObject* FindHostVehicle(const osi3::GroundTruth& ground_truth) {
    return ground_truth.has_host_vehicle_id() ? FindMovingObject(ground_truth, ground_truth.host_vehicle_id().value()) : nullptr;
}

std::optional<std::uint64_t> HostVehicleId(const osi3::SensorData& sensor_data) {
    if (sensor_data.sensor_view_size() == 0) {
        return std::nullopt;
    }
    const auto& sensor_view = sensor_data.sensor_view(0);
    if (sensor_view.has_host_vehicle_id()) {
        return sensor_view.host_vehicle_id().value();
    }
    if (sensor_view.global_ground_truth().has_host_vehicle_id()) {
        return sensor_view.global_ground_truth().host_vehicle_id().value();
    }
    return std::nullopt;
}

const osi3::MovingObject* FindHostVehicle(const osi3::SensorData& sensor_data) {
    const std::optional<std::uint64_t> id = HostVehicleId(sensor_data);
    return id ? FindMovingObject(sensor_data.sensor_view(0).global_ground_truth(), *id) : nullptr;
}

}  // namespace vecosim::osi
