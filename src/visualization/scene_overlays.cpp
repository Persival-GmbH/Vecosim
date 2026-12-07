// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_overlays.h"

#include <iomanip>
#include <sstream>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "assets/gltf_bounds.h"
#include "osi/host_vehicle.h"
#include "osi/osi_normalization.h"
#include "scene/scene_style.h"
#include "visualization/scene_composer.h"

namespace vecosim::visualization {

namespace {

using scene::SceneStyle;

/// Half the width of the lane centerlines: tubes of 1 cm radius.
constexpr float kLaneHalfWidth = 0.01F;
/// Width of the bounding box wireframes on screen.
constexpr float kBoundingBoxWidthPixels = 1.5F;
/// Width of the line from a moving object up to its short information on screen.
constexpr float kInformationLineWidthPixels = 4.0F;
/// Scale of the world coordinate system model.
constexpr float kWorldFrameScale = 1.0F;
/// Scale of the coordinate systems of the host vehicle and its sensors.
constexpr float kVehicleFrameScale = 0.25F;
constexpr double kMetersPerSecondToKilometersPerHour = 3.6;
constexpr int kSpeedDecimals = 2;

glm::vec3 Vector(const osi3::Vector3d& vector) { return {static_cast<float>(vector.x()), static_cast<float>(vector.y()), static_cast<float>(vector.z())}; }

glm::vec3 Angles(const osi3::Orientation3d& orientation) {
    return {static_cast<float>(orientation.roll()), static_cast<float>(orientation.pitch()), static_cast<float>(orientation.yaw())};
}

glm::mat3 Rotation(const osi3::Orientation3d& orientation) {
    const glm::mat3 rotation(PoseMatrix(glm::vec3(0.0F), Angles(orientation)));
    return rotation;
}

void AddLanes(const osi3::GroundTruth& ground_truth, SceneOverlays& overlays) {
    render::LineSet lanes;
    lanes.color = SceneStyle::kLaneCenterline;
    lanes.half_width = kLaneHalfWidth;
    for (const auto& lane : ground_truth.lane()) {
        const auto& centerline = lane.classification().centerline();
        for (int i = 0; i + 1 < centerline.size(); ++i) {
            lanes.segments.push_back(Vector(centerline[i]));
            lanes.segments.push_back(Vector(centerline[i + 1]));
        }
    }
    if (!lanes.segments.empty()) {
        overlays.lines.push_back(std::move(lanes));
    }
}

void AddBoundingBox(const glm::mat4& box_matrix, SceneOverlays& overlays) {
    render::LineSet box;
    box.segments = render::BoxEdgeSegments(box_matrix);
    box.color = SceneStyle::kBoundingBoxWireframe;
    box.screen_width_pixels = kBoundingBoxWidthPixels;
    box.screen_width_anchor = glm::vec3(box_matrix[3]);
    overlays.lines.push_back(std::move(box));
}

void AddShortInformation(const osi3::MovingObject& object, SceneOverlays& overlays) {
    const glm::vec3 position = Vector(object.base().position());
    const glm::vec3 top = position + glm::vec3(0.0F, 0.0F, static_cast<float>(object.base().dimension().height()));
    render::LineSet line;
    line.segments = {position, top};
    line.color = SceneStyle::kInformationLine;
    line.screen_width_pixels = kInformationLineWidthPixels;
    line.screen_width_anchor = position;
    overlays.lines.push_back(std::move(line));
    overlays.labels.push_back(SceneLabel {ShortInformationText(object), top});
}

void AddFrame(CoordinateFrame frame, SceneOverlays& overlays) {
    overlays.labels.push_back(SceneLabel {frame.name, frame.position});
    overlays.coordinate_frames.push_back(std::move(frame));
}

void AddCoordinateFrames(const osi3::SensorData& sensor_data, SceneOverlays& overlays) {
    AddFrame(CoordinateFrame {glm::vec3(0.0F), glm::mat3(1.0F), kWorldFrameScale, "World"}, overlays);
    const osi3::MovingObject* host = osi::FindHostVehicle(sensor_data);
    if (host == nullptr) {
        return;
    }
    const auto& base = host->base();
    const glm::vec3 rear_axle = Vector(base.position()) + Rotation(base.orientation()) * Vector(host->vehicle_attributes().bbcenter_to_rear());
    AddFrame(CoordinateFrame {rear_axle, Rotation(base.orientation()), kVehicleFrameScale, "Ego moving object"}, overlays);
    for (const auto& [id, mount] : CollectSensorMounts(sensor_data)) {
        CoordinateFrame frame = SensorFrame(mount.mounting_position, *host);
        frame.scale = kVehicleFrameScale;
        frame.name = SensorName(mount.type, id);
        AddFrame(std::move(frame), overlays);
    }
}

}  // namespace

std::map<int, SensorMount> CollectSensorMounts(const osi3::SensorData& sensor_data) {
    std::map<int, SensorMount> mounts;
    if (sensor_data.has_feature_data()) {
        for (const auto& lidar : sensor_data.feature_data().lidar_sensor()) {
            mounts.insert({static_cast<int>(lidar.header().sensor_id().value()), SensorMount {lidar.header().mounting_position(), MountedSensorType::kLidar}});
        }
        for (const auto& radar : sensor_data.feature_data().radar_sensor()) {
            mounts.insert({static_cast<int>(radar.header().sensor_id().value()), SensorMount {radar.header().mounting_position(), MountedSensorType::kRadar}});
        }
    }
    if (sensor_data.sensor_view_size() > 0) {
        for (const auto& camera : sensor_data.sensor_view(0).camera_sensor_view()) {
            const auto& configuration = camera.view_configuration();
            mounts.insert({static_cast<int>(configuration.sensor_id().value()), SensorMount {configuration.mounting_position(), MountedSensorType::kCamera}});
        }
    }
    return mounts;
}

std::string SensorName(const MountedSensorType type, const int id) {
    switch (type) {
        case MountedSensorType::kRadar:
            return "Radar " + std::to_string(id);
        case MountedSensorType::kCamera:
            return "Camera " + std::to_string(id);
        case MountedSensorType::kLidar:
        default:
            return "Lidar " + std::to_string(id);
    }
}

CoordinateFrame SensorFrame(const osi3::MountingPosition& mounting_position, const osi3::MovingObject& vehicle) {
    const auto& base = vehicle.base();
    const glm::mat3 rotation = Rotation(base.orientation());
    CoordinateFrame frame;
    frame.position = rotation * Vector(mounting_position.position()) + Vector(base.position()) + rotation * Vector(vehicle.vehicle_attributes().bbcenter_to_rear());
    frame.rotation = rotation * Rotation(mounting_position.orientation());
    return frame;
}

std::string ShortInformationText(const osi3::MovingObject& object) {
    const float speed = glm::length(Vector(object.base().velocity()) * static_cast<float>(kMetersPerSecondToKilometersPerHour));
    std::ostringstream text;
    text << "ID : " << object.id().value() << " /  " << std::fixed << std::setprecision(kSpeedDecimals) << speed << " km/h";
    return text.str();
}

SceneOverlays ComposeOverlays(const osi3::SensorData& sensor_data, const SceneVisibility& visibility) {
    SceneOverlays overlays;
    const osi3::GroundTruth* ground_truth = osi::GroundTruthOf(sensor_data);
    if (ground_truth == nullptr) {
        return overlays;
    }
    if (visibility.lanes) {
        AddLanes(*ground_truth, overlays);
    }
    if (visibility.bounding_boxes && visibility.moving_objects) {
        for (const auto& object : ground_truth->moving_object()) {
            AddBoundingBox(DefaultBoxMatrix(object.base()), overlays);
        }
    }
    if (visibility.bounding_boxes && visibility.stationary_objects) {
        for (const auto& object : ground_truth->stationary_object()) {
            AddBoundingBox(DefaultBoxMatrix(object.base()), overlays);
        }
    }
    if (visibility.short_information && visibility.moving_objects) {
        for (const auto& object : ground_truth->moving_object()) {
            AddShortInformation(object, overlays);
        }
    }
    if (visibility.coordinate_systems) {
        AddCoordinateFrames(sensor_data, overlays);
    }
    return overlays;
}

void AddSensorCoordinateFrames(const osi3::SensorData& sensor_data, const osi3::MovingObject* host, const std::string& stream, SceneOverlays& overlays) {
    if (host == nullptr) {
        return;
    }
    for (const auto& [id, mount] : CollectSensorMounts(sensor_data)) {
        CoordinateFrame frame = SensorFrame(mount.mounting_position, *host);
        frame.scale = kVehicleFrameScale;
        frame.name = stream.empty() ? SensorName(mount.type, id) : stream + ": " + SensorName(mount.type, id);
        AddFrame(std::move(frame), overlays);
    }
}

glm::mat4 CoordinateFrameMatrix(const CoordinateFrame& frame) {
    const glm::mat4 pose = glm::translate(glm::mat4(1.0F), frame.position) * glm::mat4(frame.rotation);
    return glm::scale(pose, glm::vec3(frame.scale)) * assets::GltfToOsiMatrix();
}

}  // namespace vecosim::visualization
