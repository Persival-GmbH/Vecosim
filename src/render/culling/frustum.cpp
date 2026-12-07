// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/frustum.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_access.hpp>

namespace vecosim::render {

namespace {

constexpr std::size_t kNearPlane = 4;

}  // namespace

Frustum::Frustum(const glm::mat4& clip_from_space) {
    // Gribb-Hartmann: combine the rows of the (column-major) matrix.
    const glm::vec4 row0 = glm::row(clip_from_space, 0);
    const glm::vec4 row1 = glm::row(clip_from_space, 1);
    const glm::vec4 row2 = glm::row(clip_from_space, 2);
    const glm::vec4 row3 = glm::row(clip_from_space, 3);

    planes_.at(0) = NormalizePlane(row3 + row0);           // left
    planes_.at(1) = NormalizePlane(row3 - row0);           // right
    planes_.at(2) = NormalizePlane(row3 + row1);           // bottom
    planes_.at(3) = NormalizePlane(row3 - row1);           // top
    planes_.at(kNearPlane) = NormalizePlane(row3 + row2);  // near
    planes_.at(5) = NormalizePlane(row3 - row2);           // far
}

Frustum Frustum::ForShadowCasters(const glm::mat4& light_space_matrix) {
    Frustum frustum(light_space_matrix);
    // A plane with a zero normal and a positive offset has every point on its inner side.
    frustum.planes_.at(kNearPlane) = glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);
    return frustum;
}

glm::vec4 Frustum::NormalizePlane(const glm::vec4& plane) {
    const float length = std::sqrt((plane.x * plane.x) + (plane.y * plane.y) + (plane.z * plane.z));
    return length > 0.0F ? plane / length : plane;
}

bool Frustum::IntersectsAabb(const glm::vec3& min, const glm::vec3& max) const {
    return std::all_of(planes_.begin(), planes_.end(), [&](const glm::vec4& plane) {
        // The corner furthest along the plane normal (p-vertex) decides whether the box is entirely outside.
        const glm::vec3 p_vertex(plane.x >= 0.0F ? max.x : min.x, plane.y >= 0.0F ? max.y : min.y, plane.z >= 0.0F ? max.z : min.z);
        return glm::dot(glm::vec3(plane), p_vertex) + plane.w >= 0.0F;
    });
}

}  // namespace vecosim::render
