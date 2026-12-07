// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_HOST_VEHICLE_H_
#define VECOSIM_OSI_HOST_VEHICLE_H_

#include <cstdint>
#include <optional>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"

namespace vecosim::osi {

/**
 * @brief Finds the host vehicle among the moving objects of a ground truth.
 * @param ground_truth The ground truth.
 * @return The moving object whose id is the ground truth's host_vehicle_id, or nullptr if the id is not set or no
 * moving object has it.
 */
const osi3::MovingObject* FindHostVehicle(const osi3::GroundTruth& ground_truth);

/**
 * @brief The id of the host vehicle of a SensorData message.
 *
 * Taken from the first sensor view's `host_vehicle_id` if it is set, otherwise from the `host_vehicle_id` of its ground
 * truth (OSI allows either). GroundTruth and SensorView traces are normalized into SensorData, so this serves
 * every message type.
 *
 * @param sensor_data The message, normalized.
 * @return The id, or no value if neither is set.
 */
std::optional<std::uint64_t> HostVehicleId(const osi3::SensorData& sensor_data);

/**
 * @brief Finds the host vehicle of a SensorData message, which its sensors are mounted on.
 *
 * The host vehicle is the moving object of the ground truth with the HostVehicleId() of the message.
 *
 * @param sensor_data The message, normalized.
 * @return The host vehicle, or nullptr if no id is set or no moving object has it.
 */
const osi3::MovingObject* FindHostVehicle(const osi3::SensorData& sensor_data);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_HOST_VEHICLE_H_
