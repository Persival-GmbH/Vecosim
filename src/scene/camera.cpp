// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/camera.h"

#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>

namespace vecosim::scene {

namespace {
constexpr float kMinimumEyeDistance = 1e-6F;
constexpr float kDefaultEyeDistance = 2.0F;
constexpr float kNearPlaneFactor = 0.01F;
constexpr float kMinimumNearPlane = 0.001F;
constexpr float kMaximumNearPlane = 0.1F;
constexpr float kFarPlaneFactor = 100.0F;
constexpr float kMinimumFarPlane = 15000.0F;

glm::vec3 Rotated(const glm::vec3& vector, const float radians, const glm::vec3& axis) { return {glm::rotate(glm::mat4(1.0F), radians, axis) * glm::vec4(vector, 0.0F)}; }
}  // namespace

Camera::Camera(const glm::vec3& eye, const glm::vec3& center, const glm::vec3& up) : eye_(eye), center_(center), up_(up) {
    // Written so that NaN lengths count as degenerate, too.
    const bool finite = IsFinite(eye_) && IsFinite(center_) && IsFinite(up_);
    const bool degenerate = !finite || !(glm::length(eye_ - center_) >= kMinimumEyeDistance) || !(glm::length(glm::cross(up_, center_ - eye_)) >= kMinimumEyeDistance);
    if (degenerate) {
        center_ = glm::vec3(0.0F);
        eye_ = center_ + glm::normalize(glm::vec3(-1.0F, -1.0F, 1.0F)) * kDefaultEyeDistance;
        up_ = glm::vec3(0.0F, 0.0F, 1.0F);
    }
    const glm::vec3 front = center_ - eye_;
    const glm::vec3 left = glm::cross(up_, front);
    up_ = glm::normalize(glm::cross(front, left));
}

glm::mat4 Camera::ViewMatrix() const { return glm::lookAt(eye_, center_, up_); }

void Camera::MoveLocal(const float truck_left, const float pedestal_up, const float dolly_in) {
    const glm::vec3 translation = truck_left * Left() + pedestal_up * up_ + dolly_in * Front();
    eye_ += translation;
    center_ += translation;
}

void Camera::RotateLocal(const float roll_right, const float tilt_down, const float pan_left) {
    const glm::vec3 front = center_ - eye_;
    up_ = Rotated(up_, roll_right, front);
    const glm::vec3 left = glm::cross(up_, front);
    const glm::vec3 tilted_front = Rotated(front, tilt_down, left);
    up_ = Rotated(up_, tilt_down, left);
    center_ = eye_ + Rotated(tilted_front, pan_left, up_);
}

void Camera::RotateWorld(const float radians, const glm::vec3& axis) {
    center_ = eye_ + Rotated(center_ - eye_, radians, axis);
    up_ = Rotated(up_, radians, axis);
}

const glm::vec3& Camera::Eye() const { return eye_; }

const glm::vec3& Camera::Center() const { return center_; }

const glm::vec3& Camera::Up() const { return up_; }

glm::vec3 Camera::Front() const { return glm::normalize(center_ - eye_); }

glm::vec3 Camera::Left() const { return glm::normalize(glm::cross(up_, center_ - eye_)); }

float Camera::Distance() const { return glm::length(center_ - eye_); }

glm::mat4 ProjectionMatrix(const Camera& camera, const float aspect_ratio) {
    const float distance = camera.Distance();
    const float near_plane = std::clamp(distance * kNearPlaneFactor, kMinimumNearPlane, kMaximumNearPlane);
    const float far_plane = std::max(distance * kFarPlaneFactor, kMinimumFarPlane);
    return glm::perspective(glm::radians(kFieldOfViewDegrees), aspect_ratio, near_plane, far_plane);
}

}  // namespace vecosim::scene
