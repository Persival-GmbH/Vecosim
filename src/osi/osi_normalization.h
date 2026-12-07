// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_OSI_NORMALIZATION_H_
#define VECOSIM_OSI_OSI_NORMALIZATION_H_

#include <cstddef>
#include <cstdint>
#include <optional>

#include "osi_sensordata.pb.h"

#include "osi/osi_message_type.h"

namespace vecosim::osi {

/**
 * @brief Converts an OSI timestamp to nanoseconds.
 * @param timestamp The timestamp.
 * @return The timestamp in nanoseconds, or no value if it is invalid or not representable in 64-bit nanoseconds.
 */
std::optional<std::int64_t> ToNanoseconds(const osi3::Timestamp& timestamp);

/**
 * @brief Parses a serialized OSI message into an empty SensorData and normalizes it there, e.g. into a
 * message on an arena (MessageArenaPool); ParseNormalized() uses it too, so both paths normalize alike.
 *
 * @param sensor_data An empty message that receives the normalized message; undefined content if parsing fails.
 * @param data Serialized message.
 * @param size Size of the serialized message in bytes; more than `INT_MAX` bytes cannot be parsed.
 * @param type Type of the serialized message.
 * @return Whether the data was parsed; false if it cannot be parsed, is too large, or the type is not displayable (IsDisplayable()).
 */
bool ParseNormalizedInto(osi3::SensorData& sensor_data, const char* data, std::size_t size, OsiMessageType type);

/**
 * @brief Parses a serialized OSI message and normalizes it into a SensorData message.
 *
 * A GroundTruth is wrapped into `sensor_view[0].global_ground_truth`, a SensorView into `sensor_view[0]`; a
 * SensorData is parsed as is. Used for trace files and, later, for TCP streams.
 *
 * @param data Serialized message.
 * @param size Size of the serialized message in bytes.
 * @param type Type of the serialized message.
 * @return The normalized message, or no value if the data cannot be parsed or the type is not displayable (IsDisplayable()).
 */
std::optional<osi3::SensorData> ParseNormalized(const char* data, std::size_t size, OsiMessageType type);

/**
 * @brief Returns the ground truth contained in a normalized message.
 * @param sensor_data A normalized message.
 * @return The ground truth of the first SensorView, or nullptr if there is no SensorView.
 */
const osi3::GroundTruth* GroundTruthOf(const osi3::SensorData& sensor_data);

/**
 * @brief Returns the interface version of the original (top-level) message.
 * @param sensor_data A normalized message.
 * @param type Type of the original message.
 * @return The version, or nullptr if the normalized message has no SensorView for a GroundTruth or SensorView type.
 */
const osi3::InterfaceVersion* OriginalVersionOf(const osi3::SensorData& sensor_data, OsiMessageType type);

/**
 * @brief Returns the timestamp of the original (top-level) message in nanoseconds.
 * @param sensor_data A normalized message.
 * @param type Type of the original message.
 * @return The timestamp, or no value if the message has no timestamp.
 */
std::optional<std::int64_t> OriginalTimestampOf(const osi3::SensorData& sensor_data, OsiMessageType type);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_OSI_NORMALIZATION_H_
