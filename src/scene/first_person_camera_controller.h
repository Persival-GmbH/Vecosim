// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_FIRST_PERSON_CAMERA_CONTROLLER_H_
#define VECOSIM_SCENE_FIRST_PERSON_CAMERA_CONTROLLER_H_

#include "scene/camera_controller.h"

namespace vecosim::scene {

/**
 * @brief "First person" camera: move freely with the keyboard and look around with the mouse.
 *
 * W and S move forward and backward, A and D to the left and right, E and Q up and down, all in camera space. Dragging
 * with the left mouse button looks around: horizontally around the world up axis, vertically up and down, at most to
 * just short of straight up or down, so the view never turns over. The wheel moves forward and backward.
 */
class FirstPersonCameraController final : public CameraController {
   public:
    using CameraController::CameraController;

    [[nodiscard]] CameraMode Mode() const override;
    bool Drag(const glm::vec2& cursor_delta, DragAction action) override;
    void Scroll(float steps) override;
    bool Move(const MovementKeys& keys, float elapsed_seconds) override;

    /**
     * @param speed Movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
     * @return Distance one wheel step moves, in meters.
     */
    [[nodiscard]] static float StepDistance(float speed);

    /**
     * @param speed Movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
     * @return Speed of a movement key, in meters per second.
     */
    [[nodiscard]] static float MetersPerSecond(float speed);

    /// Highest angle the view direction reaches above or below the horizon, in radians (just short of 90 degrees).
    static constexpr float kMaximumPitch = 1.5608F;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_FIRST_PERSON_CAMERA_CONTROLLER_H_
