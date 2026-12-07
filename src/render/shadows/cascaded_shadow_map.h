// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADOWS_CASCADED_SHADOW_MAP_H_
#define VECOSIM_RENDER_SHADOWS_CASCADED_SHADOW_MAP_H_

#include <array>
#include <vector>

#include <glm/glm.hpp>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/**
 * @brief Distance from the camera beyond which nothing casts or receives a shadow, in meters.
 *
 * Deliberately much shorter than the camera far plane. A cascade spends its fixed resolution over its whole range, so
 * stretching the last one to the far plane leaves it far too coarse; geometry past this distance renders unshadowed:
 * it falls outside the last cascade's light frustum, which the shadow sampler treats as lit.
 */
inline constexpr float kShadowMaxDistance = 2000.0F;

/// Largest number of cascades; the shader's light space matrix block holds this many.
inline constexpr int kMaxShadowCascades = 16;

/**
 * @brief The cascade layout of one shadow quality.
 */
struct CascadeSettings {
    int cascade_count = 0;              ///< Number of cascades, 0 for no shadows.
    std::vector<float> cascade_splits;  ///< View-space distances bounding the cascades; cascade_count + 1 increasing values.
    int resolution = 0;                 ///< Edge length of each cascade's square depth map, in texels.
};

/**
 * @brief The cascade layout of a shadow quality.
 *
 * Low: 3 cascades of 2048 texels, Medium: 4 of 4096, High: 5 of 8192, Ultra: 5 of 12288, all ending at
 * kShadowMaxDistance. Off has no cascades.
 *
 * @param quality The shadow quality.
 * @return The cascade layout.
 */
CascadeSettings CascadeSettingsFor(ShadowQuality quality);

/**
 * @brief The eight corners of a view frustum in world space and their center.
 */
struct ShadowFrustum {
    std::array<glm::vec3, 8> corners {};  ///< Near plane (bottom left, bottom right, top right, top left), then the far plane.
    glm::vec3 center {0.0F};              ///< Average of the corners.
};

/**
 * @brief Computes the world-space corners of the frustum seen through a view and a projection matrix.
 * @param view_matrix World to camera.
 * @param projection_matrix Camera to clip space (OpenGL convention, depth -1 to 1).
 * @return The corners and their center.
 */
ShadowFrustum ComputeShadowFrustum(const glm::mat4& view_matrix, const glm::mat4& projection_matrix);

/**
 * @brief Replaces the near and far planes of a perspective projection.
 *
 * Keeps the field of view, the aspect ratio and any off-center shift; only the depth mapping changes. For
 * glm::perspective(fov, aspect, n, f) this yields exactly glm::perspective(fov, aspect, near_plane, far_plane).
 *
 * @param projection A perspective projection (OpenGL convention).
 * @param near_plane The new near distance, greater than 0.
 * @param far_plane The new far distance, greater than near_plane.
 * @return The projection with the new depth range.
 */
glm::mat4 PerspectiveWithDepthRange(const glm::mat4& projection, float near_plane, float far_plane);

/**
 * @brief Computes the light space (orthographic projection times light view) matrix of every cascade.
 *
 * Each cascade covers the slice of the camera frustum between two consecutive splits: the slice is enclosed in a
 * sphere, which the light looks at from the light direction; the orthographic projection is snapped to whole shadow
 * map texels, which keeps the shadow edges from shimmering while the camera moves.
 *
 * @param settings The cascade layout.
 * @param view_matrix World to camera.
 * @param projection_matrix Camera to clip space; a perspective projection whose depth range is replaced per cascade.
 * @param light_direction Unit direction from the scene toward the light, in world space.
 * @return settings.cascade_count matrices.
 */
std::vector<glm::mat4> CalculateLightSpaceMatrices(const CascadeSettings& settings, const glm::mat4& view_matrix, const glm::mat4& projection_matrix,
                                                   const glm::vec3& light_direction);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADOWS_CASCADED_SHADOW_MAP_H_
