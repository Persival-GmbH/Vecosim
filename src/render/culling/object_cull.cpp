// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/object_cull.h"

#include <cmath>

namespace vecosim::render {

namespace {

bool IsFinite(const glm::vec3& vector) { return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z); }

}  // namespace

bool IsCulled(const Frustum& frustum, const std::optional<Aabb>& bounds, const bool culling_enabled) {
    if (!culling_enabled || !bounds || !IsFinite(bounds->min) || !IsFinite(bounds->max)) {
        return false;
    }
    return !frustum.IntersectsAabb(bounds->min, bounds->max);
}

}  // namespace vecosim::render
