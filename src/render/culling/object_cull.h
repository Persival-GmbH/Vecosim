// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_CULLING_OBJECT_CULL_H_
#define VECOSIM_RENDER_CULLING_OBJECT_CULL_H_

#include <optional>

#include <glm/glm.hpp>

#include "render/culling/frustum.h"

namespace vecosim::render {

/**
 * @brief An axis-aligned bounding box.
 */
struct Aabb {
    glm::vec3 min {0.0F};  ///< Minimum corner.
    glm::vec3 max {0.0F};  ///< Maximum corner.
};

/**
 * @brief Decides whether an object can be skipped because the pass cannot see it.
 *
 * The color passes cull against the camera frustum. The shadow pass culls against the light volume of the cascade it
 * renders (Frustum::ForShadowCasters()), never against the camera: an object outside the camera frustum can still cast
 * a shadow into view.
 *
 * @param frustum The frustum of the pass, in the space of the box.
 * @param bounds The object's bounding box, or no value if it has none. An object whose extent is unknown (or not
 *   finite) is always drawn, because it cannot be proven to be invisible.
 * @param culling_enabled False to draw everything regardless of the frustum.
 * @return True if the object may be skipped.
 */
bool IsCulled(const Frustum& frustum, const std::optional<Aabb>& bounds, bool culling_enabled);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_CULLING_OBJECT_CULL_H_
