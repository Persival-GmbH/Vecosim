// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/trackball_camera_controller.h"

#include <algorithm>

namespace vecosim::scene {

CameraMode TrackballCameraController::Mode() const { return CameraMode::kPanAndRotate; }

bool TrackballCameraController::Drag(const glm::vec2& cursor_delta, const DragAction action) {
    switch (action) {
        case DragAction::kTurn: {
            if (cursor_delta == glm::vec2(0.0F)) {
                return false;
            }
            SetCamera(Orbit(GetCamera(), cursor_delta));
            return true;
        }
        case DragAction::kPan: {
            if (cursor_delta == glm::vec2(0.0F)) {
                return false;
            }
            const float distance = GetCamera().Distance();
            Camera camera = GetCamera();
            camera.MoveLocal(kPanPerPixel * cursor_delta.x * distance, kPanPerPixel * cursor_delta.y * distance, 0.0F);
            SetCamera(camera);
            return true;
        }
        case DragAction::kZoom: {
            // Moving the cursor to the right moves towards the center, but not closer than kMinimumCenterDistance.
            float offset = kZoomDragPerPixel * cursor_delta.x;
            if (offset > 0.0F) {
                offset = std::min(offset, std::max(GetCamera().Distance() - kMinimumCenterDistance, 0.0F));
            }
            if (offset == 0.0F) {
                return false;
            }
            const Camera& camera = GetCamera();
            SetCamera(Camera(camera.Eye() + (camera.Front() * offset), camera.Center(), kWorldUp));
            return true;
        }
    }
    return false;
}

void TrackballCameraController::Scroll(const float steps) { SetCamera(ZoomToCenter(GetCamera(), steps, Speed())); }

}  // namespace vecosim::scene
