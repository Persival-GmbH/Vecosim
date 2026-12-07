// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/osi_normalization.h"

#include <limits>

namespace vecosim::osi {

std::optional<std::int64_t> ToNanoseconds(const osi3::Timestamp& timestamp) {
    constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;
    constexpr std::int64_t kMaxSeconds = std::numeric_limits<std::int64_t>::max() / kNanosecondsPerSecond - 1;
    const std::int64_t seconds = timestamp.seconds();
    const std::int64_t nanos = timestamp.nanos();
    if (seconds < -kMaxSeconds || seconds > kMaxSeconds || nanos < 0 || nanos >= kNanosecondsPerSecond) {
        return std::nullopt;
    }
    return seconds * kNanosecondsPerSecond + nanos;
}

bool ParseNormalizedInto(osi3::SensorData& sensor_data, const char* data, const std::size_t size, const OsiMessageType type) {
    if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const int length = static_cast<int>(size);
    switch (type) {
        case OsiMessageType::kSensorData:
            return sensor_data.ParseFromArray(data, length);
        case OsiMessageType::kSensorView:
            return sensor_data.add_sensor_view()->ParseFromArray(data, length);
        case OsiMessageType::kGroundTruth:
            return sensor_data.add_sensor_view()->mutable_global_ground_truth()->ParseFromArray(data, length);
        case OsiMessageType::kSensorViewConfiguration:
        case OsiMessageType::kTrafficCommand:
        case OsiMessageType::kTrafficCommandUpdate:
        case OsiMessageType::kTrafficUpdate:
        case OsiMessageType::kMotionRequest:
        case OsiMessageType::kStreamingUpdate:
        case OsiMessageType::kHostVehicleData:
            // Not displayable: there is no SensorData to normalize into.
            return false;
    }
    return false;
}

std::optional<osi3::SensorData> ParseNormalized(const char* data, const std::size_t size, const OsiMessageType type) {
    osi3::SensorData sensor_data;
    if (!ParseNormalizedInto(sensor_data, data, size, type)) {
        return std::nullopt;
    }
    return sensor_data;
}

const osi3::GroundTruth* GroundTruthOf(const osi3::SensorData& sensor_data) {
    if (sensor_data.sensor_view_size() == 0) {
        return nullptr;
    }
    return &sensor_data.sensor_view(0).global_ground_truth();
}

const osi3::InterfaceVersion* OriginalVersionOf(const osi3::SensorData& sensor_data, const OsiMessageType type) {
    if (type == OsiMessageType::kSensorData) {
        return &sensor_data.version();
    }
    if (sensor_data.sensor_view_size() == 0) {
        return nullptr;
    }
    const osi3::SensorView& sensor_view = sensor_data.sensor_view(0);
    return type == OsiMessageType::kSensorView ? &sensor_view.version() : &sensor_view.global_ground_truth().version();
}

std::optional<std::int64_t> OriginalTimestampOf(const osi3::SensorData& sensor_data, const OsiMessageType type) {
    if (type == OsiMessageType::kSensorData) {
        return sensor_data.has_timestamp() ? ToNanoseconds(sensor_data.timestamp()) : std::nullopt;
    }
    if (sensor_data.sensor_view_size() == 0) {
        return std::nullopt;
    }
    const osi3::SensorView& sensor_view = sensor_data.sensor_view(0);
    if (type == OsiMessageType::kSensorView) {
        return sensor_view.has_timestamp() ? ToNanoseconds(sensor_view.timestamp()) : std::nullopt;
    }
    const osi3::GroundTruth& ground_truth = sensor_view.global_ground_truth();
    return ground_truth.has_timestamp() ? ToNanoseconds(ground_truth.timestamp()) : std::nullopt;
}

}  // namespace vecosim::osi
