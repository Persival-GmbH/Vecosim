// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_CAMERA_MANAGER_H_
#define VECOSIM_SCENE_CAMERA_MANAGER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "scene/camera.h"
#include "scene/camera_controller.h"
#include "scene/camera_mode.h"
#include "scene/camera_scene.h"
#include "scene/scene_builder.h"

namespace vecosim::scene {

class TrackObjectCameraController;

/**
 * @brief The camera of the 3D view with its three modes: First Person, Pan & Rotate and Track Object.
 *
 * Switching the mode keeps the camera pose and the speed; Track Object moves the camera to the tracked object while
 * keeping its offset. The tracked object is the one chosen with SetTrackedObject(), otherwise the host vehicle,
 * otherwise the first moving object seen. Reset() returns to the default view behind the host vehicle in every mode
 * (in Track Object, behind the tracked object).
 */
class CameraManager {
   public:
    /**
     * @brief Creates the camera, looking at the origin until the first frame arrives.
     * @param mode The initial mode.
     * @param speed The initial movement speed.
     */
    explicit CameraManager(CameraMode mode = CameraMode::kTrackObject, float speed = kMaximumCameraSpeed);
    ~CameraManager();
    CameraManager(const CameraManager&) = delete;
    CameraManager(CameraManager&&) = delete;
    CameraManager& operator=(const CameraManager&) = delete;
    CameraManager& operator=(CameraManager&&) = delete;

    /// @return The current mode.
    [[nodiscard]] CameraMode Mode() const;

    /**
     * @brief Switches the mode, keeping the camera pose and the speed.
     * @param mode The new mode.
     */
    void SetMode(CameraMode mode);

    /// @return The movement speed.
    [[nodiscard]] float Speed() const;

    /**
     * @brief Sets the movement speed ("Moving speed" slider).
     * @param speed The speed; clamped to kMinimumCameraSpeed to kMaximumCameraSpeed.
     */
    void SetSpeed(float speed);

    /// @return The current camera.
    [[nodiscard]] const Camera& GetCamera() const;

    /**
     * @brief Replaces the camera pose; in Track Object mode, the camera keeps the new offset to the tracked object.
     * @param camera The new camera.
     */
    void SetCamera(const Camera& camera);

    /**
     * @brief Applies a mouse drag, see CameraController::Drag().
     * @param cursor_delta Cursor movement in pixels.
     * @param action What the drag does.
     * @return True if the camera changed.
     */
    bool Drag(const glm::vec2& cursor_delta, DragAction action);

    /**
     * @brief Applies mouse wheel steps, see CameraController::Scroll().
     * @param steps Wheel steps; positive moves towards the view direction.
     */
    void Scroll(float steps);

    /**
     * @brief Moves the camera with the held movement keys (First Person only).
     * @param keys The held keys.
     * @param elapsed_seconds Time the keys were held since the last call.
     * @return True if the camera changed.
     */
    bool Move(const MovementKeys& keys, float elapsed_seconds);

    /**
     * @brief Takes the moving objects of a new frame; in Track Object mode, the camera follows the tracked object.
     * @param scene The camera scene of the frame.
     * @return True if the tracking targets or the tracked object changed.
     */
    bool ShowScene(CameraScene scene);

    /// @brief Forgets the moving objects and the chosen object, e.g. before the first frame of another trace.
    void StartNewScene();

    /**
     * @brief Returns to the default view: behind the host vehicle (in Track Object mode, behind the tracked object, or,
     * if it is not in the frame, as soon as it returns). A scene without host vehicle is fitted into the view instead;
     * without either, the camera stays.
     * @param bounds Box of all objects of the scene, used if there is no host vehicle.
     */
    void Reset(const std::optional<Bounds>& bounds);

    /**
     * @brief Chooses the object Track Object follows; the camera jumps to its default view.
     * @param id OSI id of the moving object.
     */
    void SetTrackedObject(std::uint64_t id);

    /// @return The OSI id of the object Track Object follows, or no value if there is no moving object.
    [[nodiscard]] std::optional<std::uint64_t> TrackedObject() const;

    /// @return The moving objects seen since StartNewScene(), for the "Track object" choice.
    [[nodiscard]] const std::vector<TrackingTarget>& TrackingTargets() const;

   private:
    void Follow();

    std::unique_ptr<CameraController> controller_;
    TrackObjectCameraController* track_controller_ = nullptr;  ///< controller_ in Track Object mode, otherwise null.
    CameraScene scene_;
    scene::TrackingTargets targets_;
    std::optional<std::uint64_t> chosen_id_;    ///< Object chosen by the user.
    std::optional<std::uint64_t> followed_id_;  ///< Object the Track Object camera followed last.
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_CAMERA_MANAGER_H_
