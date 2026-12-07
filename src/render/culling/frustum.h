// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_CULLING_FRUSTUM_H_
#define VECOSIM_RENDER_CULLING_FRUSTUM_H_

#include <array>

#include <glm/glm.hpp>

namespace vecosim::render {

/**
 * @brief View frustum for culling geometry that a pass cannot see.
 *
 * Extracts the six half-space planes from a combined projection * view (* model) matrix with the Gribb-Hartmann
 * method and tests axis-aligned bounding boxes against them. The planes live in the space the matrix maps from: built
 * from projection * view * model, the frustum tests boxes given in model coordinates.
 */
class Frustum {
   public:
    /**
     * @brief Builds the frustum planes.
     * @param clip_from_space Matrix mapping the tested space to clip space, e.g. projection * view.
     */
    explicit Frustum(const glm::mat4& clip_from_space);

    /**
     * @brief Builds the frustum that bounds the shadow casters of one light view.
     *
     * The shadow pass renders with depth clamping, so geometry in front of the light's near plane is not clipped but
     * flattened onto it, and still writes depth into the shadow map. Culling against the near plane would therefore
     * drop casters that do shade the cascade. Geometry beyond the far plane is clamped to the far depth, which never
     * passes the depth test against a cleared map, so the far plane and the four side planes remain safe to cull
     * against.
     *
     * @param light_space_matrix Light projection * light view (* model) matrix of the cascade.
     * @return A frustum without a near plane.
     */
    static Frustum ForShadowCasters(const glm::mat4& light_space_matrix);

    /**
     * @brief Tests whether an axis-aligned box intersects the frustum (conservatively: a box near a frustum corner may
     * be reported as intersecting although it is outside).
     * @param min Minimum corner of the box.
     * @param max Maximum corner of the box.
     * @return True if the box is fully or partially inside, false if it is entirely outside.
     */
    [[nodiscard]] bool IntersectsAabb(const glm::vec3& min, const glm::vec3& max) const;

   private:
    static glm::vec4 NormalizePlane(const glm::vec4& plane);

    std::array<glm::vec4, 6> planes_ {};  ///< Left, right, bottom, top, near, far; normals point inside.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_CULLING_FRUSTUM_H_
