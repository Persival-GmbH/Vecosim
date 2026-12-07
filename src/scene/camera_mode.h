// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_CAMERA_MODE_H_
#define VECOSIM_SCENE_CAMERA_MODE_H_

#include <cstdint>

namespace vecosim::scene {

/// How the user moves the camera of the 3D view.
enum class CameraMode : std::uint8_t {
    kFirstPerson,   ///< "First person": move freely with the keyboard, look around with the mouse.
    kPanAndRotate,  ///< "Pan & rotate": rotate around, pan and zoom to a temporarily fixed point.
    kTrackObject,   ///< "Track object": follow a moving object, by default the host vehicle.
};

/// Last camera mode, for range checks.
inline constexpr CameraMode kLastCameraMode = CameraMode::kTrackObject;

/// Slowest camera movement speed ("Moving speed" 1 of 100).
inline constexpr float kMinimumCameraSpeed = 0.01F;
/// Fastest and default camera movement speed ("Moving speed" 100 of 100).
inline constexpr float kMaximumCameraSpeed = 1.0F;

/**
 * @brief The camera settings of the left viewport menu that are kept between sessions.
 */
struct CameraSettings {
    /// Camera mode for OSI traces and TCP streams. Asset inspection will get its own mode (default Pan & Rotate).
    CameraMode mode = CameraMode::kTrackObject;
    /// Movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed; scales zooming and first-person movement.
    float speed = kMaximumCameraSpeed;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_CAMERA_MODE_H_
