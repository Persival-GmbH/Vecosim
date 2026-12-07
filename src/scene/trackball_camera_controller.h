// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_TRACKBALL_CAMERA_CONTROLLER_H_
#define VECOSIM_SCENE_TRACKBALL_CAMERA_CONTROLLER_H_

#include "scene/camera_controller.h"

namespace vecosim::scene {

/**
 * @brief "Pan & rotate" camera: rotates around a temporarily fixed point (the camera center), pans and zooms.
 *
 * Turning rotates around the center (see Orbit()); panning moves camera and center parallel to the view plane, scaled
 * by the distance to the center; a zoom drag moves the camera along the view direction, but never past the center; the
 * wheel zooms by a speed-dependent factor (see ZoomToCenter()).
 */
class TrackballCameraController final : public CameraController {
   public:
    using CameraController::CameraController;

    [[nodiscard]] CameraMode Mode() const override;
    bool Drag(const glm::vec2& cursor_delta, DragAction action) override;
    void Scroll(float steps) override;

    /// Pan distance per pixel of cursor movement, relative to the distance to the center.
    static constexpr float kPanPerPixel = 0.001F;
    /// Zoom drag distance per pixel of horizontal cursor movement, in meters.
    static constexpr float kZoomDragPerPixel = 0.01F;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_TRACKBALL_CAMERA_CONTROLLER_H_
