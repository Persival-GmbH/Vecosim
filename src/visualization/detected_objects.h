// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_DETECTED_OBJECTS_H_
#define VECOSIM_VISUALIZATION_DETECTED_OBJECTS_H_

#include <optional>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"
#include <glm/glm.hpp>

#include "render/overlay/overlay_geometry.h"
#include "report/report.h"
#include "visualization/detected_object_style.h"

namespace vecosim::visualization {

/// Added to every edge of a detected object's box, so that it does not z-fight with the ground truth model it wraps.
constexpr float kDetectedObjectBoxMargin = 0.01F;

/// Half the width of the outline of a detected object's box, in meters.
constexpr float kDetectedObjectOutlineHalfWidth = 0.04F;

/**
 * @param sensor_data The message.
 * @return The kinds of detected objects it contains.
 */
DetectedObjectKinds DetectedObjectKindsOf(const osi3::SensorData& sensor_data);

/**
 * @brief Transform from the virtual sensor frame of the detected objects to the world.
 *
 * The detected objects of a SensorData message are given in its virtual sensor frame, `SensorData.mounting_position`,
 * which is relative to the reference point of the host vehicle (rear axle center); it is not the frame of a physical
 * sensor (`feature_data.*.header.mounting_position`). The chain is the same as for the sensor point clouds (see
 * SensorToWorldMatrix()): virtual sensor -> mounting pose -> vehicle reference point (position + R_vehicle *
 * bbcenter_to_rear) -> world, with the host vehicle of osi::FindHostVehicle().
 *
 * Without host vehicle the vehicle frame is the world frame; without `mounting_position` the virtual sensor frame is the
 * vehicle frame.
 *
 * @param sensor_data The message.
 * @return The transform.
 */
glm::mat4 VirtualSensorToWorldMatrix(const osi3::SensorData& sensor_data);

/**
 * @brief Transform of the unit box (-0.5 to 0.5 on every axis) to the box of a detected object in the world.
 *
 * The box is centered at the object position (the center of its bounding box) and rotated by the object orientation,
 * both in the virtual sensor frame; the rotations compose as matrices, R_world = R_vehicle * R_mount * R_object. Its
 * edges are the length, width and height of the object, each 1 m if missing, plus kDetectedObjectBoxMargin.
 *
 * @param base Position, orientation and dimension of the detected object, in the virtual sensor frame.
 * @param sensor_to_world The transform from the virtual sensor frame to the world (VirtualSensorToWorldMatrix()).
 * @return The box matrix, or no value if it is not finite (e.g. a NaN or infinite position, orientation or dimension).
 */
std::optional<glm::mat4> DetectedObjectBoxMatrix(const osi3::BaseMoving& base, const glm::mat4& sensor_to_world);

/// @copydoc DetectedObjectBoxMatrix(const osi3::BaseMoving&, const glm::mat4&)
std::optional<glm::mat4> DetectedObjectBoxMatrix(const osi3::BaseStationary& base, const glm::mat4& sensor_to_world);

/**
 * @brief The box of one detected object.
 */
struct DetectedObjectBox {
    glm::mat4 box_matrix {1.0F};                            ///< Transform of the unit box into the world.
    glm::vec4 color {1.0F};                                 ///< Display color with the opacity of the fill.
    DetectedObjectKind kind = DetectedObjectKind::kMoving;  ///< Moving or stationary.
};

/**
 * @brief The detected objects of a message, ready to draw, and the problems found reading them.
 */
struct DetectedObjects {
    std::vector<DetectedObjectBox> boxes;  ///< Shown objects: moving ones first, then stationary ones, each in message order.
    render::LineSet outlines;              ///< The 12 edges of every box, in scene::SceneStyle::kDetectedObjectOutline.
    std::vector<report::Report> problems;  ///< Problems of the message, independent of the options.
};

/**
 * @brief Composes the detected objects of a message as translucent boxes with outlines.
 *
 * Every `SensorData.moving_object[]` and `stationary_object[]` of a kind shown in the options becomes a box
 * (DetectedObjectBoxMatrix(), placed with VirtualSensorToWorldMatrix()) in the color of its kind with
 * scene::SceneStyle::kDetectedObjectOpacity, and its edges become outlines kDetectedObjectOutlineHalfWidth wide.
 *
 * Problems, identical for every frame with the same problem so that the Reporter counts their repeats:
 * - Info if the message has detected objects but no `mounting_position`;
 * - Warning per kind if objects are left out because their box is not finite (their pose or dimension, the mounting
 *   position or the host vehicle pose is not).
 *
 * @param sensor_data The message.
 * @param options Which kinds are shown, and their colors.
 * @return The boxes, outlines and problems.
 */
DetectedObjects ComposeDetectedObjects(const osi3::SensorData& sensor_data, const DetectedObjectOptions& options);

/**
 * @brief Composes the detected objects of a message of one stream on a given host vehicle: the host vehicle of the
 * ground-truth source, which carries the sensors of every stream.
 *
 * As ComposeDetectedObjects(const osi3::SensorData&, const DetectedObjectOptions&), but the problems name the stream in
 * their source.
 *
 * @param sensor_data The message.
 * @param options Which kinds are shown, and their colors.
 * @param host The host vehicle the virtual sensor frame is relative to, or nullptr (it is then the world frame).
 * @param stream The producer of a live stream; empty for a trace or a TCP connection.
 * @return The boxes, their outlines and the problems.
 */
DetectedObjects ComposeDetectedObjects(const osi3::SensorData& sensor_data, const DetectedObjectOptions& options, const osi3::MovingObject* host, const std::string& stream);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_DETECTED_OBJECTS_H_
