// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/first_person_camera_controller.h"

#include <algorithm>
#include <cmath>

namespace vecosim::scene {

namespace {

/// @name Movement per step: a base distance plus a speed-dependent one (one wheel step, or one key step of
/// kKeyStepSeconds).
/// @{
constexpr float kBaseStepDistance = 0.015F;
constexpr float kSpeedStepDistance = 1.5F;
/// @}

/// Duration of one key step: the movement keys move StepDistance() every 15 ms while held.
constexpr float kKeyStepSeconds = 0.015F;

float Axis(const bool positive, const bool negative) { return (positive ? 1.0F : 0.0F) - (negative ? 1.0F : 0.0F); }

/// @return Angle of the view direction above the horizon, in radians.
float Pitch(const Camera& camera) { return std::asin(std::clamp(camera.Front().z, -1.0F, 1.0F)); }

}  // namespace

CameraMode FirstPersonCameraController::Mode() const { return CameraMode::kFirstPerson; }

bool FirstPersonCameraController::Drag(const glm::vec2& cursor_delta, const DragAction action) {
    if (action != DragAction::kTurn) {
        return false;
    }
    const float pan_left = -kTurnPerPixel * cursor_delta.x;
    float tilt_down = kTurnPerPixel * cursor_delta.y;
    if (pan_left == 0.0F && tilt_down == 0.0F) {
        return false;
    }
    // Stop just short of straight up or down; a view that is already steeper (e.g. from Pan & Rotate) may only flatten.
    const float pitch = Pitch(GetCamera());
    const float limit = std::max(kMaximumPitch, std::abs(pitch));
    tilt_down = pitch - std::clamp(pitch - tilt_down, -limit, limit);

    Camera camera = GetCamera();
    camera.RotateLocal(0.0F, tilt_down, 0.0F);
    camera.RotateWorld(pan_left, kWorldUp);
    // Rebuilt from world up, so that rounding errors of the rotations never add up to a rolled view.
    SetCamera(Camera(camera.Eye(), camera.Center(), kWorldUp));
    return true;
}

void FirstPersonCameraController::Scroll(const float steps) {
    if (steps == 0.0F || !std::isfinite(steps)) {
        return;
    }
    Camera camera = GetCamera();
    camera.MoveLocal(0.0F, 0.0F, StepDistance(Speed()) * steps);
    SetCamera(camera);
}

bool FirstPersonCameraController::Move(const MovementKeys& keys, const float elapsed_seconds) {
    const float truck_left = Axis(keys.left, keys.right);
    const float pedestal_up = Axis(keys.up, keys.down);
    const float dolly_in = Axis(keys.forward, keys.backward);
    if ((truck_left == 0.0F && pedestal_up == 0.0F && dolly_in == 0.0F) || !(elapsed_seconds > 0.0F)) {
        return false;
    }
    const float distance = MetersPerSecond(Speed()) * elapsed_seconds;
    Camera camera = GetCamera();
    camera.MoveLocal(truck_left * distance, pedestal_up * distance, dolly_in * distance);
    SetCamera(camera);
    return true;
}

float FirstPersonCameraController::StepDistance(const float speed) {
    return kBaseStepDistance + (kSpeedStepDistance * std::clamp(speed, kMinimumCameraSpeed, kMaximumCameraSpeed));
}

float FirstPersonCameraController::MetersPerSecond(const float speed) { return StepDistance(speed) / kKeyStepSeconds; }

}  // namespace vecosim::scene
