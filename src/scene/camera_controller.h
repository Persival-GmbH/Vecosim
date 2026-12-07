// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_CAMERA_CONTROLLER_H_
#define VECOSIM_SCENE_CAMERA_CONTROLLER_H_

#include <cstdint>
#include <optional>

#include <glm/glm.hpp>

#include "scene/camera.h"
#include "scene/camera_mode.h"

namespace vecosim::scene {

/// World up axis of the OSI world frame; all camera modes keep it up on screen.
inline const glm::vec3 kWorldUp {0.0F, 0.0F, 1.0F};

/// Turn angle per pixel of cursor movement, in radians.
inline constexpr float kTurnPerPixel = 0.01F;

/// What a mouse drag does to the camera.
enum class DragAction : std::uint8_t {
    kTurn,  ///< Turn the view: look around (First Person) or rotate around the center (Pan & Rotate, Track Object).
    kPan,   ///< Move the camera and its center parallel to the view plane (Pan & Rotate).
    kZoom,  ///< Move the camera towards or away from its center (Pan & Rotate).
};

/**
 * @brief Maps the mouse buttons and modifier keys of a drag to its action.
 *
 * Every mode turns with the left mouse button. Pan & Rotate pans with Ctrl + left or the middle mouse button and zooms
 * with Alt + left.
 *
 * @param mode The camera mode.
 * @param left_button True while the left mouse button is held.
 * @param middle_button True while the middle mouse button is held.
 * @param control True while Ctrl is held.
 * @param alt True while Alt is held.
 * @return The action, or no value if the drag does nothing in this mode.
 */
std::optional<DragAction> DragActionFor(CameraMode mode, bool left_button, bool middle_button, bool control, bool alt);

/// The movement keys held down (First Person: W, S, A, D, E, Q).
struct MovementKeys {
    bool forward = false;   ///< W
    bool backward = false;  ///< S
    bool left = false;      ///< A
    bool right = false;     ///< D
    bool up = false;        ///< E
    bool down = false;      ///< Q

    /// @return True if any movement key is held.
    [[nodiscard]] bool Any() const { return forward || backward || left || right || up || down; }
};

/**
 * @brief Base of the camera modes: holds the camera and the movement speed and turns user input into camera motion.
 *
 * Input-independent: the view widget translates mouse and keyboard events into Drag(), Scroll() and Move() calls.
 */
class CameraController {
   public:
    /**
     * @brief Creates a controller.
     * @param camera The initial camera.
     * @param speed Movement speed, clamped to kMinimumCameraSpeed to kMaximumCameraSpeed.
     */
    CameraController(const Camera& camera, float speed);
    virtual ~CameraController() = default;
    CameraController(const CameraController&) = delete;
    CameraController(CameraController&&) = delete;
    CameraController& operator=(const CameraController&) = delete;
    CameraController& operator=(CameraController&&) = delete;

    /// @return The camera mode this controller implements.
    [[nodiscard]] virtual CameraMode Mode() const = 0;

    /// @return The current camera.
    [[nodiscard]] const Camera& GetCamera() const;

    /**
     * @brief Replaces the camera, e.g. to keep the view when the mode changes or to reset it.
     * @param camera The new camera.
     */
    void SetCamera(const Camera& camera);

    /// @return The movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
    [[nodiscard]] float Speed() const;

    /**
     * @brief Sets the movement speed ("Moving speed" slider), which scales zooming and first-person movement.
     * @param speed The speed; clamped to kMinimumCameraSpeed to kMaximumCameraSpeed.
     */
    void SetSpeed(float speed);

    /**
     * @brief Applies a mouse drag.
     * @param cursor_delta Cursor movement in pixels (x to the right, y down).
     * @param action What the drag does, see DragActionFor().
     * @return True if the camera changed.
     */
    virtual bool Drag(const glm::vec2& cursor_delta, DragAction action) = 0;

    /**
     * @brief Applies mouse wheel steps.
     * @param steps Wheel steps; positive (wheel turned away from the user) moves towards the view direction.
     */
    virtual void Scroll(float steps) = 0;

    /**
     * @brief Moves the camera with the held movement keys; only First Person moves.
     * @param keys The held keys.
     * @param elapsed_seconds Time the keys were held since the last call.
     * @return True if the camera changed.
     */
    virtual bool Move(const MovementKeys& keys, float elapsed_seconds);

   private:
    Camera camera_;
    float speed_;
};

/**
 * @brief Rotates a camera around its center: a horizontal cursor movement turns around the world up axis, a vertical
 * one tilts around the camera's left axis. A tilt over the pole is dropped, so the camera never turns upside down.
 * @param camera The camera.
 * @param cursor_delta Cursor movement in pixels.
 * @return The rotated camera.
 */
Camera Orbit(const Camera& camera, const glm::vec2& cursor_delta);

/**
 * @brief Zooms towards the center by a speed-dependent factor per wheel step: at full speed, one step shortens the
 * distance by 15 %. Zooming out by a number of steps undoes zooming in by the same number of steps.
 * @param camera The camera.
 * @param steps Wheel steps; positive zooms in.
 * @param speed Movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
 * @return The zoomed camera; it never reaches its center.
 */
Camera ZoomToCenter(const Camera& camera, float steps, float speed);

/**
 * @param speed Movement speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
 * @return The factor one wheel step towards the center multiplies the distance with.
 */
float ZoomFactorPerStep(float speed);

/// Closest distance a zoom brings the camera to its center, in meters.
inline constexpr float kMinimumCenterDistance = 0.01F;

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_CAMERA_CONTROLLER_H_
