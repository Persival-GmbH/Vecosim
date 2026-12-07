// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_CAMERA_SCENE_H_
#define VECOSIM_SCENE_CAMERA_SCENE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"

#include "scene/default_camera.h"

namespace vecosim::scene {

/**
 * @brief A moving object the camera can track.
 */
struct TrackableObject {
    std::uint64_t id = 0;  ///< OSI id of the moving object.
    TargetPose pose;       ///< Its pose in the frame.
};

/**
 * @brief What the camera needs to know about a frame: the moving objects and the host vehicle.
 */
struct CameraScene {
    std::optional<std::uint64_t> host_id;  ///< Id of the host vehicle, if the frame names one.
    std::vector<TrackableObject> objects;  ///< The moving objects with a valid pose, in the order of the ground truth.
};

/**
 * @brief Extracts the moving objects and the host vehicle of a ground truth.
 * @param ground_truth The ground truth of the frame.
 * @param host_id Id of the host vehicle, e.g. osi::HostVehicleId() of the message.
 * @return The camera scene.
 */
CameraScene CameraSceneOf(const osi3::GroundTruth& ground_truth, std::optional<std::uint64_t> host_id);

/**
 * @brief Extracts the moving objects and the host vehicle of a ground truth, with the host vehicle it names.
 * @param ground_truth The ground truth of the frame.
 * @return The camera scene.
 */
CameraScene CameraSceneOf(const osi3::GroundTruth& ground_truth);

/**
 * @brief Extracts the moving objects and the host vehicle of a frame; the host vehicle is osi::HostVehicleId(), so a
 * host named only by the sensor view counts too.
 * @param sensor_data The normalized frame.
 * @return The camera scene; empty without ground truth.
 */
CameraScene CameraSceneOf(const osi3::SensorData& sensor_data);

/**
 * @param scene A camera scene.
 * @param id OSI id of a moving object.
 * @return The pose of the object, or no value if the scene does not contain it.
 */
std::optional<TargetPose> FindTarget(const CameraScene& scene, std::uint64_t id);

/**
 * @brief An entry of the "Track object" choice.
 */
struct TrackingTarget {
    std::uint64_t id = 0;   ///< OSI id of the moving object.
    bool host = false;      ///< True for the host vehicle.
    bool in_frame = false;  ///< False if the object was in an earlier frame, but is not in the current one.

    /// @return True if both entries are equal.
    bool operator==(const TrackingTarget& other) const { return id == other.id && host == other.host && in_frame == other.in_frame; }

    /// @return True if the entries differ.
    bool operator!=(const TrackingTarget& other) const { return !(*this == other); }
};

/**
 * @param target An entry of the "Track object" choice.
 * @return Its label: the id, followed by " (host)" for the host vehicle and " (not in frame)" for an absent object.
 */
std::string TrackingTargetLabel(const TrackingTarget& target);

/**
 * @brief All moving objects seen since the scene was cleared, for the "Track object" choice.
 *
 * Objects keep the order in which they first appeared. Objects missing from the current frame stay in the list and
 * are marked as not in the frame.
 */
class TrackingTargets {
   public:
    /**
     * @brief Adds the objects of a new frame and updates the host and in-frame marks.
     * @param scene The camera scene of the frame.
     * @return True if the list changed.
     */
    bool Update(const CameraScene& scene);

    /// @brief Forgets all objects, e.g. when another trace is opened.
    void Clear();

    /// @return The objects, in the order of their first appearance.
    [[nodiscard]] const std::vector<TrackingTarget>& Entries() const;

   private:
    std::vector<TrackingTarget> entries_;
    std::unordered_set<std::uint64_t> known_ids_;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_CAMERA_SCENE_H_
