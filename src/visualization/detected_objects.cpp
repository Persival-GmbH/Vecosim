// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/detected_objects.h"

#include <cmath>
#include <string>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "assets/object_geometry_choice.h"
#include "osi/host_vehicle.h"
#include "scene/scene_style.h"
#include "visualization/scene_composer.h"
#include "visualization/sensor_point_clouds.h"

namespace vecosim::visualization {

namespace {

constexpr const char* kReportSource = "Detected objects";

glm::vec3 Vector(const osi3::Vector3d& vector) { return {static_cast<float>(vector.x()), static_cast<float>(vector.y()), static_cast<float>(vector.z())}; }

glm::vec3 Angles(const osi3::Orientation3d& orientation) {
    return {static_cast<float>(orientation.roll()), static_cast<float>(orientation.pitch()), static_cast<float>(orientation.yaw())};
}

bool IsFinite(const glm::mat4& matrix) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            if (!std::isfinite(matrix[column][row])) {
                return false;
            }
        }
    }
    return true;
}

template <typename Base>
std::optional<glm::mat4> BoxMatrixOf(const Base& base, const glm::mat4& sensor_to_world) {
    const glm::mat4 pose = sensor_to_world * PoseMatrix(Vector(base.position()), Angles(base.orientation()));
    const glm::mat4 box_matrix = glm::scale(pose, assets::DefaultBoxSize(base.dimension()) + kDetectedObjectBoxMargin);
    return IsFinite(box_matrix) ? std::optional<glm::mat4>(box_matrix) : std::nullopt;
}

/// Adds the boxes of one kind; returns false if objects had to be left out.
template <typename Objects>
bool AddBoxes(const Objects& objects, const DetectedObjectKind kind, const glm::mat4& sensor_to_world, const DetectedObjectOptions& options, DetectedObjects& detected) {
    const DetectedObjectStyle& style = options.Of(kind);
    bool complete = true;
    for (const auto& object : objects) {
        const std::optional<glm::mat4> box_matrix = BoxMatrixOf(object.base(), sensor_to_world);
        if (!box_matrix) {
            complete = false;
            continue;
        }
        if (!style.visible) {
            continue;
        }
        detected.boxes.push_back(DetectedObjectBox {*box_matrix, glm::vec4(style.color, scene::SceneStyle::kDetectedObjectOpacity), kind});
        const std::vector<glm::vec3> edges = render::BoxEdgeSegments(*box_matrix);
        detected.outlines.segments.insert(detected.outlines.segments.end(), edges.begin(), edges.end());
    }
    return complete;
}

report::Report NotFiniteWarning(const DetectedObjectKind kind) {
    const std::string objects = kind == DetectedObjectKind::kMoving ? "moving_object" : "stationary_object";
    return report::Report {report::Severity::kWarning, kReportSource,
                           "One or more SensorData." + objects +
                               " entries are not shown: their position, orientation or dimension, SensorData.mounting_position or the pose of the host vehicle is not "
                               "a finite number.",
                           "Set finite values in base.position, base.orientation and base.dimension of every SensorData." + objects +
                               ", in SensorData.mounting_position and in the base of the host vehicle."};
}

}  // namespace

DetectedObjectKinds DetectedObjectKindsOf(const osi3::SensorData& sensor_data) {
    return DetectedObjectKinds {sensor_data.moving_object_size() > 0, sensor_data.stationary_object_size() > 0};
}

glm::mat4 VirtualSensorToWorldMatrix(const osi3::SensorData& sensor_data) {
    // A missing mounting position reads as the default message: no offset, no rotation.
    return SensorToWorldMatrix(sensor_data.mounting_position(), osi::FindHostVehicle(sensor_data));
}

std::optional<glm::mat4> DetectedObjectBoxMatrix(const osi3::BaseMoving& base, const glm::mat4& sensor_to_world) { return BoxMatrixOf(base, sensor_to_world); }

std::optional<glm::mat4> DetectedObjectBoxMatrix(const osi3::BaseStationary& base, const glm::mat4& sensor_to_world) { return BoxMatrixOf(base, sensor_to_world); }

DetectedObjects ComposeDetectedObjects(const osi3::SensorData& sensor_data, const DetectedObjectOptions& options) {
    return ComposeDetectedObjects(sensor_data, options, osi::FindHostVehicle(sensor_data), {});
}

DetectedObjects ComposeDetectedObjects(const osi3::SensorData& sensor_data, const DetectedObjectOptions& options, const osi3::MovingObject* host, const std::string& stream) {
    DetectedObjects detected;
    detected.outlines.color = scene::SceneStyle::kDetectedObjectOutline;
    detected.outlines.half_width = kDetectedObjectOutlineHalfWidth;
    const DetectedObjectKinds kinds = DetectedObjectKindsOf(sensor_data);
    if (!kinds.moving && !kinds.stationary) {
        return detected;
    }
    if (!sensor_data.has_mounting_position()) {
        detected.problems.push_back(report::Report {report::Severity::kInfo, kReportSource,
                                                    "SensorData.mounting_position is not set; the detected objects are placed relative to the reference point of "
                                                    "the host vehicle (rear axle center).",
                                                    "Set SensorData.mounting_position to the virtual sensor frame the detected objects are given in."});
    }
    // A missing mounting position reads as the default message: no offset, no rotation.
    const glm::mat4 sensor_to_world = SensorToWorldMatrix(sensor_data.mounting_position(), host);
    detected.boxes.reserve(static_cast<std::size_t>(sensor_data.moving_object_size()) + static_cast<std::size_t>(sensor_data.stationary_object_size()));
    if (!AddBoxes(sensor_data.moving_object(), DetectedObjectKind::kMoving, sensor_to_world, options, detected)) {
        detected.problems.push_back(NotFiniteWarning(DetectedObjectKind::kMoving));
    }
    if (!AddBoxes(sensor_data.stationary_object(), DetectedObjectKind::kStationary, sensor_to_world, options, detected)) {
        detected.problems.push_back(NotFiniteWarning(DetectedObjectKind::kStationary));
    }
    if (!stream.empty()) {
        for (auto& problem : detected.problems) {
            problem.source = stream + ": " + problem.source;
        }
    }
    return detected;
}

}  // namespace vecosim::visualization
