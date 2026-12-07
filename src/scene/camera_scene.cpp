// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_scene.h"

#include <algorithm>
#include <unordered_set>

#include "osi/host_vehicle.h"
#include "osi/osi_normalization.h"
#include "scene/osi_rotation.h"

namespace vecosim::scene {

namespace {

TargetPose PoseOf(const osi3::BaseMoving& base) {
    const auto& orientation = base.orientation();
    TargetPose pose;
    pose.position = glm::vec3(static_cast<float>(base.position().x()), static_cast<float>(base.position().y()), static_cast<float>(base.position().z()));
    pose.rotation = OsiRotationMatrix(static_cast<float>(orientation.yaw()), static_cast<float>(orientation.pitch()), static_cast<float>(orientation.roll()));
    pose.dimension = glm::vec3(static_cast<float>(base.dimension().length()), static_cast<float>(base.dimension().width()), static_cast<float>(base.dimension().height()));
    return pose;
}

}  // namespace

CameraScene CameraSceneOf(const osi3::GroundTruth& ground_truth) {
    return CameraSceneOf(ground_truth, ground_truth.has_host_vehicle_id() ? std::optional<std::uint64_t>(ground_truth.host_vehicle_id().value()) : std::nullopt);
}

CameraScene CameraSceneOf(const osi3::SensorData& sensor_data) {
    const osi3::GroundTruth* ground_truth = osi::GroundTruthOf(sensor_data);
    return ground_truth != nullptr ? CameraSceneOf(*ground_truth, osi::HostVehicleId(sensor_data)) : CameraScene {};
}

CameraScene CameraSceneOf(const osi3::GroundTruth& ground_truth, const std::optional<std::uint64_t> host_id) {
    CameraScene scene;
    scene.host_id = host_id;
    scene.objects.reserve(static_cast<std::size_t>(ground_truth.moving_object_size()));
    for (const auto& object : ground_truth.moving_object()) {
        const TargetPose pose = PoseOf(object.base());
        // An object with an invalid pose cannot be looked at; the camera stays until it is valid again.
        if (IsFinite(pose.position) && IsFinite(pose.rotation[0]) && IsFinite(pose.rotation[1]) && IsFinite(pose.rotation[2])) {
            scene.objects.push_back(TrackableObject {object.id().value(), pose});
        }
    }
    return scene;
}

std::optional<TargetPose> FindTarget(const CameraScene& scene, const std::uint64_t id) {
    const auto found = std::find_if(scene.objects.cbegin(), scene.objects.cend(), [id](const TrackableObject& object) { return object.id == id; });
    if (found == scene.objects.cend()) {
        return std::nullopt;
    }
    return found->pose;
}

std::string TrackingTargetLabel(const TrackingTarget& target) {
    std::string label = std::to_string(target.id);
    if (target.host) {
        label += " (host)";
    }
    if (!target.in_frame) {
        label += " (not in frame)";
    }
    return label;
}

bool TrackingTargets::Update(const CameraScene& scene) {
    bool changed = false;
    std::unordered_set<std::uint64_t> in_frame;
    in_frame.reserve(scene.objects.size());
    for (const auto& object : scene.objects) {
        in_frame.insert(object.id);
        if (known_ids_.insert(object.id).second) {
            entries_.push_back(TrackingTarget {object.id, false, true});
            changed = true;
        }
    }
    for (auto& entry : entries_) {
        const TrackingTarget updated {entry.id, scene.host_id == entry.id, in_frame.count(entry.id) != 0};
        if (updated != entry) {
            entry = updated;
            changed = true;
        }
    }
    return changed;
}

void TrackingTargets::Clear() {
    entries_.clear();
    known_ids_.clear();
}

const std::vector<TrackingTarget>& TrackingTargets::Entries() const { return entries_; }

}  // namespace vecosim::scene
