// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/overlay/overlay_geometry.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace vecosim::render {

namespace {

bool IsFinite(const glm::vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

}  // namespace

float ComputeWorldThicknessForScreenWidth(const float line_width_pixels, const float view_distance, const float projection_scale_y, const int viewport_height) {
    constexpr float kMinProjectionScale = 1e-6F;
    if (projection_scale_y <= kMinProjectionScale || viewport_height <= 0) {
        return 0.0F;
    }
    return line_width_pixels * std::abs(view_distance) / (projection_scale_y * static_cast<float>(viewport_height));
}

float ResolveHalfWidth(const LineSet& lines, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, const int viewport_height) {
    if (lines.screen_width_pixels <= 0.0F) {
        return lines.half_width;
    }
    // The lines are expanded in world space, so keeping a constant width on screen means recomputing the world-space
    // half width for the current camera distance to the anchor.
    const float view_distance = -(view_matrix * glm::vec4(lines.screen_width_anchor, 1.0F)).z;
    const float half_width = ComputeWorldThicknessForScreenWidth(lines.screen_width_pixels, view_distance, projection_matrix[1][1], viewport_height);
    return half_width > 0.0F && std::isfinite(half_width) ? half_width : lines.half_width;
}

std::vector<LineVertex> BuildLineVertices(const std::vector<LineSet>& line_sets, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, const int viewport_height,
                                          const LineWidthKind kind) {
    const auto included = [kind](const LineSet& lines) {
        const bool screen_width = lines.screen_width_pixels > 0.0F;
        return kind == LineWidthKind::kAll || (kind == LineWidthKind::kScreenWidth) == screen_width;
    };
    std::size_t count = 0;
    for (const auto& lines : line_sets) {
        count += included(lines) ? lines.segments.size() / 2 * 2 : 0;
    }
    std::vector<LineVertex> vertices;
    vertices.reserve(count);
    for (const auto& lines : line_sets) {
        if (!included(lines)) {
            continue;
        }
        const float half_width = ResolveHalfWidth(lines, view_matrix, projection_matrix, viewport_height);
        const std::size_t points = lines.segments.size() / 2 * 2;
        for (std::size_t i = 0; i < points; i += 2) {
            const glm::vec3& start = lines.segments[i];
            const glm::vec3& end = lines.segments[i + 1];
            if (!IsFinite(start) || !IsFinite(end)) {
                continue;  // corrupt input: the segment is left out
            }
            vertices.push_back(LineVertex {start, half_width, lines.color});
            vertices.push_back(LineVertex {end, half_width, lines.color});
        }
    }
    return vertices;
}

std::vector<glm::vec3> BoxEdgeSegments(const glm::mat4& box_matrix) {
    constexpr float kHalf = 0.5F;
    // Corners 0 to 3 are the bottom face, 4 to 7 the top face above them.
    const std::array<glm::vec3, 8> local {{
        {-kHalf, -kHalf, -kHalf},
        {kHalf, -kHalf, -kHalf},
        {kHalf, kHalf, -kHalf},
        {-kHalf, kHalf, -kHalf},
        {-kHalf, -kHalf, kHalf},
        {kHalf, -kHalf, kHalf},
        {kHalf, kHalf, kHalf},
        {-kHalf, kHalf, kHalf},
    }};
    constexpr std::array<std::size_t, 24> kEdges {0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7};
    std::vector<glm::vec3> segments;
    segments.reserve(kEdges.size());
    for (const std::size_t corner : kEdges) {
        segments.emplace_back(box_matrix * glm::vec4(local.at(corner), 1.0F));
    }
    return segments;
}

}  // namespace vecosim::render
