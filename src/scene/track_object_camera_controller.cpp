// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/track_object_camera_controller.h"

namespace vecosim::scene {

namespace {

/// Offsets closer than this to the world up axis (as sine of the angle) give no usable view direction.
constexpr float kMinimumOffsetTilt = 1e-3F;

/// @return True if a camera at this offset from its center can look at it with world up on screen.
bool IsUsableOffset(const glm::vec3& offset) {
    const float length = glm::length(offset);
    return length > 0.0F && glm::length(glm::cross(offset, kWorldUp)) >= kMinimumOffsetTilt * length;
}

}  // namespace

CameraMode TrackObjectCameraController::Mode() const { return CameraMode::kTrackObject; }

bool TrackObjectCameraController::Drag(const glm::vec2& cursor_delta, const DragAction action) {
    if (action != DragAction::kTurn || cursor_delta == glm::vec2(0.0F)) {
        return false;
    }
    SetCamera(Orbit(GetCamera(), cursor_delta));
    return true;
}

void TrackObjectCameraController::Scroll(const float steps) { SetCamera(ZoomToCenter(GetCamera(), steps, Speed())); }

void TrackObjectCameraController::Follow(const TargetPose& target) {
    if (default_view_requested_) {
        SetCamera(DefaultObjectCamera(target));
        default_view_requested_ = false;
    } else {
        glm::vec3 offset = GetCamera().Eye() - GetCamera().Center();
        if (previous_rotation_) {
            // The rotation of the object since the previous frame, applied to the offset in world axes.
            offset = target.rotation * glm::transpose(*previous_rotation_) * offset;
        }
        // E.g. a pitching object may turn the offset straight up; then the view starts over behind the object.
        SetCamera(IsUsableOffset(offset) ? Camera(target.position + offset, target.position, kWorldUp) : DefaultObjectCamera(target));
    }
    previous_rotation_ = target.rotation;
}

void TrackObjectCameraController::RequestDefaultView() { default_view_requested_ = true; }

void TrackObjectCameraController::ForgetTarget() { previous_rotation_.reset(); }

}  // namespace vecosim::scene
