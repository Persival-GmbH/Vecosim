// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera_controller.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>

namespace vecosim::scene {

namespace {
/// Share of the distance one wheel step zooms at full speed.
constexpr float kZoomShareAtFullSpeed = 0.15F;
}  // namespace

std::optional<DragAction> DragActionFor(const CameraMode mode, const bool left_button, const bool middle_button, const bool control, const bool alt) {
    if (mode == CameraMode::kPanAndRotate) {
        if (middle_button || (left_button && control)) {
            return DragAction::kPan;
        }
        if (left_button && alt) {
            return DragAction::kZoom;
        }
    }
    if (left_button) {
        return DragAction::kTurn;
    }
    return std::nullopt;
}

CameraController::CameraController(const Camera& camera, const float speed) : camera_(camera), speed_(std::clamp(speed, kMinimumCameraSpeed, kMaximumCameraSpeed)) {}

const Camera& CameraController::GetCamera() const { return camera_; }

void CameraController::SetCamera(const Camera& camera) { camera_ = camera; }

float CameraController::Speed() const { return speed_; }

void CameraController::SetSpeed(const float speed) {
    if (std::isfinite(speed)) {
        speed_ = std::clamp(speed, kMinimumCameraSpeed, kMaximumCameraSpeed);
    }
}

bool CameraController::Move(const MovementKeys& /*keys*/, const float /*elapsed_seconds*/) { return false; }

Camera Orbit(const Camera& camera, const glm::vec2& cursor_delta) {
    const float tilt = kTurnPerPixel * cursor_delta.y;
    const float turn = -kTurnPerPixel * cursor_delta.x;
    if (tilt == 0.0F && turn == 0.0F) {
        return camera;
    }
    const glm::quat turn_rotation = glm::angleAxis(turn, kWorldUp);
    const glm::quat tilt_rotation = glm::angleAxis(tilt, camera.Left());
    const glm::vec3 offset = camera.Eye() - camera.Center();

    glm::vec3 rotated = glm::mat3_cast(turn_rotation * tilt_rotation) * offset;
    // Do not tilt over the pole: if the up vector would flip, apply only the turn.
    const glm::vec3 new_up = glm::cross(glm::normalize(glm::cross(rotated, kWorldUp)), rotated);
    if (glm::dot(new_up, camera.Up()) < 0.0F) {
        rotated = glm::mat3_cast(turn_rotation) * offset;
    }
    return {camera.Center() + rotated, camera.Center(), kWorldUp};
}

float ZoomFactorPerStep(const float speed) { return 1.0F - (kZoomShareAtFullSpeed * std::clamp(speed, kMinimumCameraSpeed, kMaximumCameraSpeed)); }

Camera ZoomToCenter(const Camera& camera, const float steps, const float speed) {
    if (steps == 0.0F || !std::isfinite(steps)) {
        return camera;
    }
    const float distance = std::max(camera.Distance() * std::pow(ZoomFactorPerStep(speed), steps), kMinimumCenterDistance);
    return {camera.Center() - (camera.Front() * distance), camera.Center(), kWorldUp};
}

}  // namespace vecosim::scene
