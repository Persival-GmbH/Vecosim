// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/screen_projection.h"

#include <cmath>

namespace vecosim::scene {

std::optional<glm::vec2> ProjectToScreen(const glm::mat4& clip_from_world, const glm::vec3& world_point, const float screen_width, const float screen_height) {
    if (screen_width <= 0.0F || screen_height <= 0.0F) {
        return std::nullopt;
    }
    const glm::vec4 clip = clip_from_world * glm::vec4(world_point, 1.0F);
    if (clip.w <= 0.0F) {
        return std::nullopt;  // behind the camera
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (ndc.z < -1.0F || ndc.z > 1.0F) {
        return std::nullopt;
    }
    return glm::vec2((ndc.x + 1.0F) * 0.5F * screen_width, (1.0F - ndc.y) * 0.5F * screen_height);
}

bool IsNearScreen(const glm::vec2& screen_point, const float screen_width, const float screen_height, const float margin) {
    return std::isfinite(screen_point.x) && std::isfinite(screen_point.y) && screen_point.x >= -margin && screen_point.x <= screen_width + margin && screen_point.y >= -margin &&
           screen_point.y <= screen_height + margin;
}

}  // namespace vecosim::scene
