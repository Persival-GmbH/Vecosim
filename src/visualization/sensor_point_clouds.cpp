// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/sensor_point_clouds.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "osi/host_vehicle.h"
#include "scene/scene_style.h"
#include "visualization/scene_overlays.h"

namespace vecosim::visualization {

namespace {

constexpr double kSecondsToNanoseconds = 1e9;
constexpr double kHertzToMegahertz = 1e-6;
constexpr double kHertzToKilohertz = 1e-3;

/// Collects the points of one cloud; Build() shares them.
class CloudBuilder {
   public:
    CloudBuilder(const PointCloudId& id, const glm::mat4& sensor_to_world, const int count) {
        cloud_.id = id;
        cloud_.sensor_to_world = sensor_to_world;
        const auto size = static_cast<std::size_t>(std::max(count, 0));
        positions_.reserve(size);
        for (const PointChannel channel : ChannelsOf(id.kind)) {
            if (UsesValueRange(channel) || channel == PointChannel::kObjectId) {
                values_[channel].reserve(size);
            }
        }
        if (HasChannel(id.kind, PointChannel::kObjectId)) {
            cloud_.object_ids.reserve(size);
        }
    }

    /// Adds a point in the sensor frame.
    void AddPosition(const glm::dvec3& position) { positions_.emplace_back(position); }

    /// Adds the value of the last point for a channel that uses a value range.
    void AddValue(const PointChannel channel, const double value) {
        values_[channel].push_back(static_cast<float>(value));
        cloud_.extents[channel].Include(value);
    }

    /// Adds the object ID of the last point; it is kept exactly, and as the index of its distinct color.
    void AddObjectId(const std::uint64_t object_id) {
        cloud_.object_ids.push_back(object_id);
        values_[PointChannel::kObjectId].push_back(static_cast<float>(object_id % scene::SceneStyle::kDistinctColorCount));
    }

    SensorPointCloud Build() && {
        cloud_.positions = std::make_shared<const std::vector<glm::vec3>>(std::move(positions_));
        for (auto& [channel, values] : values_) {
            cloud_.values[channel] = std::make_shared<const std::vector<float>>(std::move(values));
        }
        return std::move(cloud_);
    }

   private:
    SensorPointCloud cloud_;
    std::vector<glm::vec3> positions_;
    std::map<PointChannel, std::vector<float>> values_;
};

report::Report Warning(std::string source, std::string message, std::string hint) {
    return report::Report {report::Severity::kWarning, std::move(source), std::move(message), std::move(hint)};
}

void AddLidarDetections(const osi3::LidarDetectionData& lidar, const osi3::MovingObject* host, std::vector<SensorPointCloud>& clouds) {
    const auto& header = lidar.header();
    CloudBuilder builder({PointCloudKind::kLidarDetection, header.sensor_id().value()}, SensorToWorldMatrix(header.mounting_position(), host), lidar.detection_size());
    for (const auto& detection : lidar.detection()) {
        const auto& position = detection.position();
        builder.AddPosition(SphericalToCartesian(position.distance(), position.azimuth(), position.elevation()));
        builder.AddValue(PointChannel::kIntensity, detection.intensity());
        builder.AddValue(PointChannel::kReflectivity, detection.reflectivity());
        builder.AddValue(PointChannel::kRadialVelocity, detection.radial_velocity());
        builder.AddObjectId(detection.object_id().value());
    }
    clouds.push_back(std::move(builder).Build());
}

void AddRadarDetections(const osi3::RadarDetectionData& radar, const osi3::MovingObject* host, std::vector<SensorPointCloud>& clouds) {
    const auto& header = radar.header();
    CloudBuilder builder({PointCloudKind::kRadarDetection, header.sensor_id().value()}, SensorToWorldMatrix(header.mounting_position(), host), radar.detection_size());
    for (const auto& detection : radar.detection()) {
        const auto& position = detection.position();
        builder.AddPosition(SphericalToCartesian(position.distance(), position.azimuth(), position.elevation()));
        builder.AddValue(PointChannel::kRcs, detection.rcs());
        builder.AddValue(PointChannel::kRadialVelocity, detection.radial_velocity());
        builder.AddObjectId(detection.object_id().value());
    }
    clouds.push_back(std::move(builder).Build());
}

void AddLidarReflections(const osi3::LidarSensorView& view, const osi3::MovingObject* host, PointCloudExtraction& extraction) {
    const auto& configuration = view.view_configuration();
    const PointCloudId id {PointCloudKind::kLidarReflection, configuration.sensor_id().value()};
    const auto& directions = configuration.directions();
    const bool placeable = directions.size() == view.reflection_size();
    CloudBuilder builder(id, SensorToWorldMatrix(configuration.mounting_position(), host), placeable ? view.reflection_size() : 0);
    if (placeable) {
        for (int i = 0; i < view.reflection_size(); ++i) {
            const auto& reflection = view.reflection(i);
            const auto& direction = directions.Get(i);
            const double distance = kSpeedOfLight * reflection.time_of_flight() / 2.0;
            builder.AddPosition(glm::dvec3(direction.x(), direction.y(), direction.z()) * distance);
            builder.AddValue(PointChannel::kSignalStrength, reflection.signal_strength());
            builder.AddValue(PointChannel::kTimeOfFlight, reflection.time_of_flight() * kSecondsToNanoseconds);
            builder.AddValue(PointChannel::kDopplerShift, reflection.doppler_shift() * kHertzToMegahertz);
            builder.AddObjectId(reflection.object_id().value());
        }
    } else if (view.reflection_size() > 0) {
        // A view configuration with directions but without reflections is an empty frame, not a mismatch.
        extraction.problems.push_back(Warning(SectionTitle(id),
                                              "The lidar reflections cannot be shown: the repeated OSI fields lidar_sensor_view.view_configuration.directions and "
                                              "lidar_sensor_view.reflection do not have the same size.",
                                              "Fill view_configuration.directions with the direction of every reflection, in the order of the reflections."));
    }
    extraction.clouds.push_back(std::move(builder).Build());
}

void AddRadarReflections(const osi3::RadarSensorView& view, const osi3::MovingObject* host, std::vector<SensorPointCloud>& clouds) {
    const auto& configuration = view.view_configuration();
    CloudBuilder builder({PointCloudKind::kRadarReflection, configuration.sensor_id().value()}, SensorToWorldMatrix(configuration.mounting_position(), host),
                         view.reflection_size());
    for (const auto& reflection : view.reflection()) {
        const double distance = kSpeedOfLight * reflection.time_of_flight() / 2.0;
        builder.AddPosition(SphericalToCartesian(distance, reflection.source_horizontal_angle(), reflection.source_vertical_angle()));
        builder.AddValue(PointChannel::kSignalStrength, reflection.signal_strength());
        builder.AddValue(PointChannel::kTimeOfFlight, reflection.time_of_flight() * kSecondsToNanoseconds);
        builder.AddValue(PointChannel::kDopplerShift, reflection.doppler_shift() * kHertzToKilohertz);
    }
    clouds.push_back(std::move(builder).Build());
}

report::Report InvalidSensorViewWarning(const char* sensor) {
    const std::string name(sensor);
    return Warning("Sensor view",
                   "One or more " + name + "SensorViews contain reflections, but their " + name +
                       "SensorViewConfiguration lacks fields required to show them; their reflections are not shown.",
                   "Set sensor_id and mounting_position in the view_configuration of every " + name + "SensorView.");
}

}  // namespace

void ChannelExtent::Include(const double value) {
    if (!std::isfinite(value)) {
        return;
    }
    minimum = std::min(minimum, value);
    maximum = std::max(maximum, value);
}

glm::mat4 SensorToWorldMatrix(const osi3::MountingPosition& mounting_position, const osi3::MovingObject* host) {
    // Without host vehicle, a vehicle at the origin without rear axle offset leaves the mounting pose as it is.
    static const osi3::MovingObject kNeutralVehicle;
    const CoordinateFrame frame = SensorFrame(mounting_position, host != nullptr ? *host : kNeutralVehicle);
    return glm::translate(glm::mat4(1.0F), frame.position) * glm::mat4(frame.rotation);
}

glm::dvec3 SphericalToCartesian(const double distance, const double azimuth, const double elevation) {
    const double horizontal = distance * std::cos(elevation);
    return {horizontal * std::cos(azimuth), horizontal * std::sin(azimuth), distance * std::sin(elevation)};
}

bool IsValidSensorView(const osi3::LidarSensorView& view) {
    return view.has_view_configuration() && view.view_configuration().has_mounting_position() && view.view_configuration().has_sensor_id();
}

bool IsValidSensorView(const osi3::RadarSensorView& view) {
    return view.has_view_configuration() && view.view_configuration().has_mounting_position() && view.view_configuration().has_sensor_id();
}

std::vector<PointCloudId> PointCloudIdsOf(const osi3::SensorData& sensor_data, const std::string& stream) {
    std::vector<PointCloudId> ids;
    for (const auto& lidar : sensor_data.feature_data().lidar_sensor()) {
        ids.push_back({PointCloudKind::kLidarDetection, lidar.header().sensor_id().value()});
    }
    for (const auto& radar : sensor_data.feature_data().radar_sensor()) {
        ids.push_back({PointCloudKind::kRadarDetection, radar.header().sensor_id().value()});
    }
    if (sensor_data.sensor_view_size() > 0) {
        const auto& sensor_view = sensor_data.sensor_view(0);
        for (const auto& view : sensor_view.lidar_sensor_view()) {
            if (IsValidSensorView(view) && view.reflection_size() > 0) {
                ids.push_back({PointCloudKind::kLidarReflection, view.view_configuration().sensor_id().value()});
            }
        }
        for (const auto& view : sensor_view.radar_sensor_view()) {
            if (IsValidSensorView(view) && view.reflection_size() > 0) {
                ids.push_back({PointCloudKind::kRadarReflection, view.view_configuration().sensor_id().value()});
            }
        }
    }
    for (auto& id : ids) {
        id.stream = stream;
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

bool HasCameraSensorViews(const osi3::SensorData& sensor_data) { return sensor_data.sensor_view_size() > 0 && sensor_data.sensor_view(0).camera_sensor_view_size() > 0; }

PointCloudExtraction ExtractPointClouds(const osi3::SensorData& sensor_data) { return ExtractPointClouds(sensor_data, osi::FindHostVehicle(sensor_data), {}); }

PointCloudExtraction ExtractPointClouds(const osi3::SensorData& sensor_data, const osi3::MovingObject* host, const std::string& stream) {
    PointCloudExtraction extraction;
    for (const auto& lidar : sensor_data.feature_data().lidar_sensor()) {
        AddLidarDetections(lidar, host, extraction.clouds);
    }
    for (const auto& radar : sensor_data.feature_data().radar_sensor()) {
        AddRadarDetections(radar, host, extraction.clouds);
    }
    if (sensor_data.sensor_view_size() > 0) {
        const auto& sensor_view = sensor_data.sensor_view(0);
        bool invalid_lidar_view = false;
        for (const auto& view : sensor_view.lidar_sensor_view()) {
            if (IsValidSensorView(view)) {
                AddLidarReflections(view, host, extraction);
            } else {
                invalid_lidar_view = invalid_lidar_view || view.reflection_size() > 0;
            }
        }
        if (invalid_lidar_view) {
            extraction.problems.push_back(InvalidSensorViewWarning("Lidar"));
        }
        bool invalid_radar_view = false;
        for (const auto& view : sensor_view.radar_sensor_view()) {
            if (IsValidSensorView(view)) {
                AddRadarReflections(view, host, extraction.clouds);
            } else {
                invalid_radar_view = invalid_radar_view || view.reflection_size() > 0;
            }
        }
        if (invalid_radar_view) {
            extraction.problems.push_back(InvalidSensorViewWarning("Radar"));
        }
    }
    std::stable_sort(extraction.clouds.begin(), extraction.clouds.end(), [](const SensorPointCloud& a, const SensorPointCloud& b) { return a.id < b.id; });
    for (std::size_t i = 1; i < extraction.clouds.size(); ++i) {
        const PointCloudId& id = extraction.clouds[i].id;
        if (id == extraction.clouds[i - 1].id && (i + 1 == extraction.clouds.size() || extraction.clouds[i + 1].id != id)) {
            extraction.problems.push_back(
                Warning(SectionTitle(id), "Several sensors of this kind share the sensor ID " + std::to_string(id.sensor_id) + "; their points are shown with the same settings.",
                        "Give every sensor its own sensor_id."));
        }
    }
    if (!stream.empty()) {
        for (auto& cloud : extraction.clouds) {
            cloud.id.stream = stream;
        }
        for (auto& problem : extraction.problems) {
            problem.source = stream + ": " + problem.source;
        }
    }
    return extraction;
}

ValueRange EffectiveRange(const ChannelExtent& extent, const RangeSetting& setting) {
    const double auto_minimum = extent.IsEmpty() ? 0.0 : extent.minimum;
    const double auto_maximum = extent.IsEmpty() ? 0.0 : extent.maximum;
    return ValueRange {setting.minimum.value_or(auto_minimum), setting.maximum.value_or(auto_maximum)};
}

ColormapMapping MapToColormap(const ValueRange& range) {
    const double width = range.maximum - range.minimum;
    if (!(width > 0.0) || !std::isfinite(width)) {
        return ColormapMapping {};
    }
    const double scale = 1.0 / width;
    return ColormapMapping {static_cast<float>(scale), static_cast<float>(-range.minimum * scale)};
}

}  // namespace vecosim::visualization
