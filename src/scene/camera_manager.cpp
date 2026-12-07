// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_manager.h"

#include <algorithm>
#include <utility>

#include "scene/default_camera.h"
#include "scene/first_person_camera_controller.h"
#include "scene/track_object_camera_controller.h"
#include "scene/trackball_camera_controller.h"

namespace vecosim::scene {

namespace {

/// Camera before the first frame: behind-right of the origin, looking down at it.
Camera InitialCamera() { return FitBoundsCamera(Bounds {glm::vec3(-1.0F), glm::vec3(1.0F)}); }

}  // namespace

CameraManager::CameraManager(const CameraMode mode, const float speed) : controller_(std::make_unique<TrackballCameraController>(InitialCamera(), speed)) { SetMode(mode); }

CameraManager::~CameraManager() = default;

CameraMode CameraManager::Mode() const { return controller_->Mode(); }

void CameraManager::SetMode(const CameraMode mode) {
    if (mode == controller_->Mode()) {
        return;
    }
    const Camera camera = controller_->GetCamera();
    const float speed = controller_->Speed();
    track_controller_ = nullptr;
    switch (mode) {
        case CameraMode::kFirstPerson:
            controller_ = std::make_unique<FirstPersonCameraController>(camera, speed);
            break;
        case CameraMode::kPanAndRotate:
            controller_ = std::make_unique<TrackballCameraController>(camera, speed);
            break;
        case CameraMode::kTrackObject: {
            auto track_controller = std::make_unique<TrackObjectCameraController>(camera, speed);
            track_controller_ = track_controller.get();
            controller_ = std::move(track_controller);
            // Keep the offset of the current view; only an object change jumps to the default view.
            followed_id_ = TrackedObject();
            Follow();
            break;
        }
    }
}

float CameraManager::Speed() const { return controller_->Speed(); }

void CameraManager::SetSpeed(const float speed) { controller_->SetSpeed(speed); }

const Camera& CameraManager::GetCamera() const { return controller_->GetCamera(); }

void CameraManager::SetCamera(const Camera& camera) { controller_->SetCamera(camera); }

bool CameraManager::Drag(const glm::vec2& cursor_delta, const DragAction action) { return controller_->Drag(cursor_delta, action); }

void CameraManager::Scroll(const float steps) { controller_->Scroll(steps); }

bool CameraManager::Move(const MovementKeys& keys, const float elapsed_seconds) { return controller_->Move(keys, elapsed_seconds); }

bool CameraManager::ShowScene(CameraScene scene) {
    const std::optional<std::uint64_t> previously_tracked = TrackedObject();
    scene_ = std::move(scene);
    const bool targets_changed = targets_.Update(scene_);
    Follow();
    return targets_changed || TrackedObject() != previously_tracked;
}

void CameraManager::StartNewScene() {
    scene_ = CameraScene {};
    targets_.Clear();
    chosen_id_.reset();
    followed_id_.reset();
    if (track_controller_ != nullptr) {
        track_controller_->ForgetTarget();
    }
}

void CameraManager::Reset(const std::optional<Bounds>& bounds) {
    if (track_controller_ != nullptr) {
        if (const auto id = TrackedObject()) {
            if (const auto target = FindTarget(scene_, *id)) {
                track_controller_->RequestDefaultView();
                track_controller_->Follow(*target);
                followed_id_ = id;
            } else {
                // The tracked object is not in the frame: its default view is shown when it returns.
                followed_id_.reset();
            }
            return;
        }
    }
    if (scene_.host_id) {
        if (const auto host = FindTarget(scene_, *scene_.host_id)) {
            controller_->SetCamera(DefaultObjectCamera(*host));
            return;
        }
    }
    if (bounds) {
        controller_->SetCamera(FitBoundsCamera(*bounds));
    }
}

void CameraManager::SetTrackedObject(const std::uint64_t id) {
    chosen_id_ = id;
    Follow();
}

std::optional<std::uint64_t> CameraManager::TrackedObject() const {
    if (chosen_id_) {
        return chosen_id_;
    }
    const auto& entries = targets_.Entries();
    if (entries.empty()) {
        return std::nullopt;
    }
    const auto host = std::find_if(entries.cbegin(), entries.cend(), [](const TrackingTarget& target) { return target.host; });
    return host != entries.cend() ? host->id : entries.front().id;
}

const std::vector<TrackingTarget>& CameraManager::TrackingTargets() const { return targets_.Entries(); }

void CameraManager::Follow() {
    if (track_controller_ == nullptr) {
        return;
    }
    const auto id = TrackedObject();
    if (!id) {
        return;
    }
    if (id != followed_id_) {
        track_controller_->RequestDefaultView();
        followed_id_ = id;
    }
    if (const auto target = FindTarget(scene_, *id)) {
        track_controller_->Follow(*target);
    } else {
        track_controller_->ForgetTarget();
    }
}

}  // namespace vecosim::scene
