// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/point_cloud_style.h"

#include <algorithm>

#include "scene/scene_style.h"

namespace vecosim::visualization {

RangeSetting PointCloudStyle::RangeOf(const PointChannel channel) const {
    const auto it = ranges.find(channel);
    return it != ranges.end() ? it->second : RangeSetting {};
}

bool PointCloudStyle::operator==(const PointCloudStyle& other) const {
    return visible == other.visible && channel == other.channel && color == other.color && size_pixels == other.size_pixels && shape == other.shape && ranges == other.ranges;
}

const std::vector<PointChannel>& ChannelsOf(const PointCloudKind kind) {
    static const std::vector<PointChannel> kLidarDetection {PointChannel::kSensorId, PointChannel::kIntensity, PointChannel::kReflectivity, PointChannel::kObjectId,
                                                            PointChannel::kRadialVelocity};
    static const std::vector<PointChannel> kRadarDetection {PointChannel::kSensorId, PointChannel::kRcs, PointChannel::kObjectId, PointChannel::kRadialVelocity};
    static const std::vector<PointChannel> kLidarReflection {PointChannel::kSignalStrength, PointChannel::kTimeOfFlight, PointChannel::kDopplerShift, PointChannel::kObjectId};
    static const std::vector<PointChannel> kRadarReflection {PointChannel::kSignalStrength, PointChannel::kTimeOfFlight, PointChannel::kDopplerShift};
    switch (kind) {
        case PointCloudKind::kRadarDetection:
            return kRadarDetection;
        case PointCloudKind::kLidarReflection:
            return kLidarReflection;
        case PointCloudKind::kRadarReflection:
            return kRadarReflection;
        case PointCloudKind::kLidarDetection:
        default:
            return kLidarDetection;
    }
}

bool HasChannel(const PointCloudKind kind, const PointChannel channel) {
    const auto& channels = ChannelsOf(kind);
    return std::find(channels.begin(), channels.end(), channel) != channels.end();
}

PointChannel DefaultChannel(const PointCloudKind kind) {
    for (const PointChannel channel : ChannelsOf(kind)) {
        if (channel != PointChannel::kSensorId) {
            return channel;
        }
    }
    return PointChannel::kSensorId;
}

std::string ChannelName(const PointChannel channel) {
    switch (channel) {
        case PointChannel::kSensorId:
            return "Sensor ID";
        case PointChannel::kIntensity:
            return "Intensity";
        case PointChannel::kReflectivity:
            return "Reflectivity";
        case PointChannel::kObjectId:
            return "Object ID";
        case PointChannel::kRadialVelocity:
            return "Rel. radial velocity";
        case PointChannel::kRcs:
            return "RCS";
        case PointChannel::kSignalStrength:
            return "Signal strength";
        case PointChannel::kTimeOfFlight:
            return "Time of flight";
        case PointChannel::kDopplerShift:
        default:
            return "Doppler shift";
    }
}

bool UsesValueRange(const PointChannel channel) { return channel != PointChannel::kSensorId && channel != PointChannel::kObjectId; }

std::string ShapeName(const PointShape shape) {
    switch (shape) {
        case PointShape::kRing:
            return "Ring";
        case PointShape::kRose:
            return "Rose";
        case PointShape::kSquare:
            return "Square";
        case PointShape::kStar:
            return "Star";
        case PointShape::kCircle:
        default:
            return "Circle";
    }
}

bool IsDetection(const PointCloudKind kind) { return kind == PointCloudKind::kLidarDetection || kind == PointCloudKind::kRadarDetection; }

std::string SectionTitle(const PointCloudId& id) {
    const bool lidar = id.kind == PointCloudKind::kLidarDetection || id.kind == PointCloudKind::kLidarReflection;
    return std::string(lidar ? "Lidar " : "Radar ") + (IsDetection(id.kind) ? "detection " : "reflection ") + std::to_string(id.sensor_id);
}

PointCloudStyle DefaultStyle(const PointCloudKind kind) {
    PointCloudStyle style;
    style.channel = DefaultChannel(kind);
    style.color = scene::SceneStyle::kSensorPointCloud;
    return style;
}

}  // namespace vecosim::visualization
