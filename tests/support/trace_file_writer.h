// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_TRACE_FILE_WRITER_H_
#define VECOSIM_TESTS_SUPPORT_TRACE_FILE_WRITER_H_

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"

#include "osi/trace_writer.h"

namespace vecosim::test {

/**
 * @brief Writes a binary OSI trace: each message prefixed with its 4-byte little-endian length.
 * @param path Path of the trace file.
 * @param messages Serialized messages.
 * @param trailing_bytes Raw bytes appended after the last frame, e.g. to simulate a truncated frame.
 */
inline void WriteTraceFile(const std::filesystem::path& path, const std::vector<std::string>& messages, const std::string& trailing_bytes = "") {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    for (const auto& message : messages) {
        const auto prefix = osi::EncodeTraceFrameLength(static_cast<std::uint32_t>(message.size()));
        file.write(prefix.data(), static_cast<std::streamsize>(prefix.size()));
        file << message;
    }
    file << trailing_bytes;
}

/**
 * @brief Creates a SensorData message with a timestamp and one moving object.
 * @param seconds Timestamp seconds.
 * @param object_id Id of the moving object in the ground truth.
 * @return The serialized message.
 */
inline std::string SerializedSensorData(const std::int64_t seconds, const std::uint64_t object_id) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    auto* object = sensor_data.add_sensor_view()->mutable_global_ground_truth()->add_moving_object();
    object->mutable_id()->set_value(object_id);
    return sensor_data.SerializeAsString();
}

/**
 * @brief Creates a SensorData message with a lidar point cloud, large enough to span several read chunks.
 * @param point_count Number of lidar detections.
 * @return The message, without version or timestamp.
 */
inline osi3::SensorData SensorDataWithPointCloud(const int point_count) {
    osi3::SensorData sensor_data;
    auto* lidar = sensor_data.mutable_feature_data()->add_lidar_sensor();
    for (int i = 0; i < point_count; ++i) {
        lidar->add_detection()->mutable_position()->set_distance(1.0 + i);
    }
    return sensor_data;
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_TRACE_FILE_WRITER_H_
