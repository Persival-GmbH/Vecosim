// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_TRACK_OBJECT_CAMERA_CONTROLLER_H_
#define VECOSIM_SCENE_TRACK_OBJECT_CAMERA_CONTROLLER_H_

#include <optional>

#include <glm/glm.hpp>

#include "scene/camera_controller.h"
#include "scene/default_camera.h"

namespace vecosim::scene {

/**
 * @brief "Track object" camera: follows a moving object, by default the host vehicle.
 *
 * The camera looks at the tracked object and keeps its offset to it in the object frame, so it moves and turns with
 * the object (position and full orientation). Dragging with the left mouse button rotates around the object, the
 * wheel zooms like Pan & Rotate. When another object is tracked, the camera jumps to that object's default view
 * (DefaultObjectCamera()).
 */
class TrackObjectCameraController final : public CameraController {
   public:
    using CameraController::CameraController;

    [[nodiscard]] CameraMode Mode() const override;
    bool Drag(const glm::vec2& cursor_delta, DragAction action) override;
    void Scroll(float steps) override;

    /**
     * @brief Moves the camera with the tracked object, e.g. for every new frame.
     *
     * The first call after RequestDefaultView() places the camera at the default view; the first call after the
     * controller was created keeps the camera's offset in world axes and only moves it to the object. Later calls
     * rotate the offset by the object's rotation since the previous call.
     *
     * @param target The tracked object in the current frame.
     */
    void Follow(const TargetPose& target);

    /// @brief Makes the next Follow() place the camera at the default view, e.g. when another object is tracked.
    void RequestDefaultView();

    /**
     * @brief Forgets the object's last rotation, e.g. while it is missing from the frames: the next Follow() keeps the
     * camera's offset in world axes instead of turning it by the rotation since the object was last seen.
     */
    void ForgetTarget();

   private:
    std::optional<glm::mat3> previous_rotation_;
    bool default_view_requested_ = false;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_TRACK_OBJECT_CAMERA_CONTROLLER_H_
