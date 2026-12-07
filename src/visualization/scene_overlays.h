// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SCENE_OVERLAYS_H_
#define VECOSIM_VISUALIZATION_SCENE_OVERLAYS_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include <glm/glm.hpp>

#include "render/overlay/overlay_geometry.h"
#include "visualization/scene_visibility.h"

namespace vecosim::visualization {

/**
 * @brief A text label anchored at a point of the scene, drawn on top of the 3D view.
 */
struct SceneLabel {
    std::string text;         ///< The text (UTF-8).
    glm::vec3 anchor {0.0F};  ///< World position where the text starts (left end of the baseline).

    /// Equality, for tests.
    bool operator==(const SceneLabel& other) const { return text == other.text && anchor == other.anchor; }
};

/**
 * @brief A coordinate system shown as three axes (x red, y green, z blue), e.g. the world origin or a sensor mount.
 */
struct CoordinateFrame {
    glm::vec3 position {0.0F};  ///< Origin in the world.
    glm::mat3 rotation {1.0F};  ///< Rotation from the frame's axes to the world axes.
    float scale = 1.0F;         ///< Length of the axes relative to the coordinate system model (about 1 m).
    std::string name;           ///< Label at the origin.
};

/**
 * @brief The overlays of a scene besides its objects: lines, coordinate systems and labels.
 */
struct SceneOverlays {
    std::vector<render::LineSet> lines;              ///< Lane centerlines, bounding boxes and information lines.
    std::vector<CoordinateFrame> coordinate_frames;  ///< Coordinate systems, drawn on top of everything.
    std::vector<SceneLabel> labels;                  ///< Short information and coordinate system names.
};

/// A sensor mounted on the host vehicle, as listed in a SensorData message.
enum class MountedSensorType : std::uint8_t {
    kLidar,   ///< Lidar sensor.
    kRadar,   ///< Radar sensor.
    kCamera,  ///< Camera sensor.
};

/**
 * @brief Mounting pose of a sensor on the host vehicle.
 */
struct SensorMount {
    osi3::MountingPosition mounting_position;            ///< Relative to the vehicle reference point (rear axle center).
    MountedSensorType type = MountedSensorType::kLidar;  ///< Sensor type.
};

/**
 * @brief Collects the sensors mounted on the host vehicle, by sensor ID.
 *
 * Lidar and radar sensors come from `feature_data` (their header's mounting position), cameras from the camera sensor
 * views of the first sensor view. If several sensors share an ID, the first one is kept, in this order.
 *
 * @param sensor_data The frame.
 * @return The mounts by sensor ID.
 */
std::map<int, SensorMount> CollectSensorMounts(const osi3::SensorData& sensor_data);

/**
 * @brief Name of a sensor as shown at its coordinate system, e.g. "Lidar 3".
 * @param type The sensor type.
 * @param id The sensor ID.
 * @return The name.
 */
std::string SensorName(MountedSensorType type, int id);

/**
 * @brief Pose of a sensor in the world from its mounting position on the host vehicle.
 *
 * The position is R * mount + vehicle position + R * bbcenter_to_rear, with R the rotation of the vehicle orientation.
 * The rotation is R * R_mount: the mount orientation is relative to the vehicle frame.
 *
 * @param mounting_position The sensor mount relative to the vehicle reference point.
 * @param vehicle The host vehicle.
 * @return The pose as position and rotation.
 */
CoordinateFrame SensorFrame(const osi3::MountingPosition& mounting_position, const osi3::MovingObject& vehicle);

/**
 * @brief Text of the short information of a moving object: "ID : <id> /  <speed> km/h".
 * @param object The moving object.
 * @return The text, with the speed (length of the velocity) in km/h with two decimals.
 */
std::string ShortInformationText(const osi3::MovingObject& object);

/**
 * @brief Composes the overlays of a frame.
 *
 * - Lanes: the centerline of every lane as one set of lines of 2 cm width.
 * - Bounding boxes: the 12 edges of the box of every shown moving and stationary object, 1.5 pixels wide.
 * - Coordinate systems: the world origin ("World"), the host vehicle (osi::FindHostVehicle()) at its rear axle
 *   ("Ego moving object", position + R * bbcenter_to_rear) and the sensors mounted on it ("Lidar <id>", "Radar <id>",
 *   "Camera <id>", see SensorFrame()), each with its name as label.
 * - Short information: for every moving object (while moving objects are shown) a vertical line from its position up
 *   by its height, with ShortInformationText() at the top.
 *
 * @param sensor_data The frame; its ground truth is shown.
 * @param visibility The elements to show.
 * @return The overlays; empty if the frame has no ground truth.
 */
SceneOverlays ComposeOverlays(const osi3::SensorData& sensor_data, const SceneVisibility& visibility);

/**
 * @brief Adds the coordinate systems of the sensors of another stream's message, mounted on the host vehicle of the
 * ground-truth source, with their names as labels ("<stream>: Lidar <id>").
 * @param sensor_data The other stream's message.
 * @param host The host vehicle of the ground-truth source; nothing is added without one.
 * @param stream The producer of the stream; empty for none.
 * @param overlays Receives the coordinate systems and labels.
 */
void AddSensorCoordinateFrames(const osi3::SensorData& sensor_data, const osi3::MovingObject* host, const std::string& stream, SceneOverlays& overlays);

/**
 * @brief Model matrix of the coordinate system model for a frame.
 *
 * The model is a glTF model (y up) with the x axis along +x, the y axis along -z and the z axis along +y; it is
 * converted to the OSI frame, so that its axes match the OSI axes of the pose.
 *
 * @param frame The coordinate system.
 * @return The transform from glTF model coordinates to the world.
 */
glm::mat4 CoordinateFrameMatrix(const CoordinateFrame& frame);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SCENE_OVERLAYS_H_
