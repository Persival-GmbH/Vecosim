// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_CAMERA_H_
#define VECOSIM_SCENE_CAMERA_H_

#include <glm/glm.hpp>

namespace vecosim::scene {

/**
 * @brief A look-at camera defined by eye position, target (center) and up vector.
 *
 * Positions are in the OSI world frame (x forward, y left, z up).
 */
class Camera {
   public:
    /**
     * @brief Creates a camera. If eye and center coincide, the view direction is parallel to the up vector or a value
     * is not finite, the camera falls back to a default view of the origin.
     * @param eye Position of the camera.
     * @param center Position the camera looks at.
     * @param up Approximate up direction; orthogonalized against the view direction.
     */
    Camera(const glm::vec3& eye, const glm::vec3& center, const glm::vec3& up);

    /// @return The view matrix (world to camera).
    [[nodiscard]] glm::mat4 ViewMatrix() const;

    /**
     * @brief Moves eye and center together in camera space.
     * @param truck_left Offset to the left.
     * @param pedestal_up Offset upwards.
     * @param dolly_in Offset forwards.
     */
    void MoveLocal(float truck_left, float pedestal_up, float dolly_in);

    /**
     * @brief Turns the view direction around the eye in camera space: first roll around the view direction, then tilt
     * around the (rolled) left axis, then pan around the (tilted) up axis. The eye stays in place.
     * @param roll_right Roll angle in radians.
     * @param tilt_down Tilt angle in radians; positive values look down.
     * @param pan_left Pan angle in radians; positive values look to the left.
     */
    void RotateLocal(float roll_right, float tilt_down, float pan_left);

    /**
     * @brief Turns the view direction and the up vector around a world axis through the eye. The eye stays in place.
     * @param radians Angle in radians, counterclockwise when looking against the axis.
     * @param axis Rotation axis; need not be normalized, must not be zero.
     */
    void RotateWorld(float radians, const glm::vec3& axis);

    /// @return Position of the camera.
    [[nodiscard]] const glm::vec3& Eye() const;

    /// @return Position the camera looks at.
    [[nodiscard]] const glm::vec3& Center() const;

    /// @return Up vector, orthogonal to the view direction.
    [[nodiscard]] const glm::vec3& Up() const;

    /// @return Normalized view direction.
    [[nodiscard]] glm::vec3 Front() const;

    /// @return Normalized direction to the left of the view direction.
    [[nodiscard]] glm::vec3 Left() const;

    /// @return Distance between eye and center.
    [[nodiscard]] float Distance() const;

   private:
    glm::vec3 eye_;
    glm::vec3 center_;
    glm::vec3 up_;
};

/**
 * @param vector A vector.
 * @return True if no component is NaN or infinite.
 */
inline bool IsFinite(const glm::vec3& vector) { return !glm::any(glm::isnan(vector)) && !glm::any(glm::isinf(vector)); }

/// Vertical field of view of the 3D view, in degrees.
inline constexpr float kFieldOfViewDegrees = 45.0F;

/**
 * @brief Perspective projection of the 3D view.
 *
 * The near plane follows the distance to the camera center (1 %, between 1 mm and 10 cm), so close-ups of small
 * objects are not clipped; the far plane reaches at least 15 km, the distance the haze pass assumes for the
 * background, and is further away for cameras far from their center.
 *
 * @param camera The camera.
 * @param aspect_ratio Width divided by height of the viewport.
 * @return The projection matrix.
 */
glm::mat4 ProjectionMatrix(const Camera& camera, float aspect_ratio);

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_CAMERA_H_
