// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/lane_boundary.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "scene/scene_style.h"

namespace vecosim::visualization {

namespace {

using scene::SceneStyle;

// Typical German/European "Leitlinie" broken-line proportions, used when a boundary is classified as dashed but the
// data source did not provide per-point dash information.
constexpr float kDefaultDashLength = 3.0F;
constexpr float kDefaultGapLength = 6.0F;
constexpr float kDefaultPatternLength = kDefaultDashLength + kDefaultGapLength;
// Lower bound on per-iteration progress in AppendDefaultDashSegments, guarding against an infinite loop from
// floating-point rounding at a dash/gap boundary.
constexpr float kMinDashStep = 1e-4F;
constexpr float kMinSegmentLength = 1e-6F;
constexpr float kDefaultHalfWidth = 0.05F;
constexpr float kMinHeightForSideFaces = 0.01F;
constexpr std::size_t kFloatsPerVertex = 3;
/// Most dashes of the default pattern per boundary (about 37 km of line); longer boundaries, e.g. from corrupt
/// coordinates, are drawn solid, so that a hostile trace cannot make the mesh arbitrarily large.
constexpr std::size_t kMaxDefaultDashes = 4096;

bool IsFinite(const glm::vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

glm::vec3 Position(const osi3::Vector3d& position) { return {static_cast<float>(position.x()), static_cast<float>(position.y()), static_cast<float>(position.z())}; }

}  // namespace

LaneBoundary::LaneBoundary(const osi3::LaneBoundary& boundary) { UpdateBoundaryInformation(boundary); }

void LaneBoundary::UpdateBoundaryInformation(const osi3::LaneBoundary& boundary) {
    boundary_line_.CopyFrom(boundary.boundary_line());
    if (boundary.has_classification()) {
        color_key_ = static_cast<int>(boundary.classification().color());
        color_ = ColorFromOsiColor(boundary.classification().color());
        type_ = boundary.classification().type();
    } else {
        color_key_ = static_cast<int>(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
        color_ = SceneStyle::kLaneBoundaryWhite;
        type_ = osi3::LaneBoundary_Classification_Type_TYPE_UNKNOWN;
    }
}

glm::vec3 LaneBoundary::ColorFromOsiColor(const osi3::LaneBoundary_Classification_Color color) {
    switch (color) {
        case osi3::LaneBoundary_Classification_Color_COLOR_YELLOW:
            return SceneStyle::kLaneBoundaryYellow;
        case osi3::LaneBoundary_Classification_Color_COLOR_RED:
            return SceneStyle::kLaneBoundaryRed;
        case osi3::LaneBoundary_Classification_Color_COLOR_BLUE:
            return SceneStyle::kLaneBoundaryBlue;
        case osi3::LaneBoundary_Classification_Color_COLOR_GREEN:
            return SceneStyle::kLaneBoundaryGreen;
        case osi3::LaneBoundary_Classification_Color_COLOR_VIOLET:
            return SceneStyle::kLaneBoundaryViolet;
        case osi3::LaneBoundary_Classification_Color_COLOR_ORANGE:
            return SceneStyle::kLaneBoundaryOrange;
        case osi3::LaneBoundary_Classification_Color_COLOR_NONE:
            return SceneStyle::kLaneBoundaryNoColor;
        case osi3::LaneBoundary_Classification_Color_COLOR_WHITE:
        default:
            return SceneStyle::kLaneBoundaryWhite;
    }
}

bool LaneBoundary::NeedsDefaultDashPattern() const {
    if (type_ != osi3::LaneBoundary_Classification_Type_TYPE_DASHED_LINE) {
        return false;
    }
    return std::all_of(boundary_line_.begin(), boundary_line_.end(),
                       [](const osi3::LaneBoundary_BoundaryPoint& point) { return point.dash() == osi3::LaneBoundary_BoundaryPoint_Dash_DASH_UNKNOWN; });
}

void LaneBoundary::AppendSegmentMesh(std::vector<float>& vertices, const glm::vec3& p1, const glm::vec3& p2, const float half_width1, const float half_width2, const float height1,
                                     const float height2) {
    constexpr glm::vec3 kUp {0.0F, 0.0F, 1.0F};
    constexpr glm::vec3 kFallbackPerpendicular {1.0F, 0.0F, 0.0F};

    if (glm::distance(p1, p2) < kMinSegmentLength) {
        return;
    }

    const auto push = [&vertices](const glm::vec3& vertex) {
        vertices.push_back(vertex.x);
        vertices.push_back(vertex.y);
        vertices.push_back(vertex.z);
    };

    const glm::vec3 direction = glm::normalize(p2 - p1);
    const glm::vec3 cross = glm::cross(kUp, direction);
    const glm::vec3 perpendicular = glm::length(cross) < kMinSegmentLength ? kFallbackPerpendicular : glm::normalize(cross);

    const glm::vec3 vertex_a = p1 + half_width1 * perpendicular + height1 * kUp;
    const glm::vec3 vertex_b = p1 - half_width1 * perpendicular + height1 * kUp;
    const glm::vec3 vertex_c = p2 - half_width2 * perpendicular + height2 * kUp;
    const glm::vec3 vertex_d = p2 + half_width2 * perpendicular + height2 * kUp;

    // Top face: two triangles.
    push(vertex_a);
    push(vertex_b);
    push(vertex_d);
    push(vertex_b);
    push(vertex_c);
    push(vertex_d);

    if (std::max(height1, height2) > kMinHeightForSideFaces) {
        const glm::vec3 a_bottom = p1 + half_width1 * perpendicular;
        const glm::vec3 b_bottom = p1 - half_width1 * perpendicular;
        const glm::vec3 c_bottom = p2 - half_width2 * perpendicular;
        const glm::vec3 d_bottom = p2 + half_width2 * perpendicular;

        // Left side face.
        push(vertex_a);
        push(vertex_d);
        push(a_bottom);
        push(vertex_d);
        push(d_bottom);
        push(a_bottom);

        // Right side face.
        push(vertex_b);
        push(b_bottom);
        push(vertex_c);
        push(b_bottom);
        push(c_bottom);
        push(vertex_c);
    }
}

void LaneBoundary::AppendDefaultDashSegments(std::vector<float>& vertices, const glm::vec3& p1, const glm::vec3& p2, const float half_width1, const float half_width2,
                                             const float height1, const float height2, const float segment_start_distance) {
    const float segment_length = glm::distance(p1, p2);
    if (segment_length < kMinSegmentLength) {
        return;
    }

    float local_start = 0.0F;
    // Bounds the loop also if rounding keeps the steps at kMinDashStep: two steps per pattern, plus the remainders.
    const std::size_t max_steps = 2 * kMaxDefaultDashes + 2;
    for (std::size_t step = 0; local_start < segment_length && step < max_steps; ++step) {
        const float pattern_position = std::fmod(segment_start_distance + local_start, kDefaultPatternLength);
        const bool in_dash = pattern_position < kDefaultDashLength;
        const float phase_remaining = in_dash ? (kDefaultDashLength - pattern_position) : (kDefaultPatternLength - pattern_position);
        const float local_end = std::min(segment_length, local_start + std::max(phase_remaining, kMinDashStep));

        if (in_dash) {
            const float t0 = local_start / segment_length;
            const float t1 = local_end / segment_length;
            AppendSegmentMesh(vertices, glm::mix(p1, p2, t0), glm::mix(p1, p2, t1), glm::mix(half_width1, half_width2, t0), glm::mix(half_width1, half_width2, t1),
                              glm::mix(height1, height2, t0), glm::mix(height1, height2, t1));
        }

        local_start = local_end;
    }
}

void LaneBoundary::AppendMeshData(std::vector<float>& vertices) const {
    if (boundary_line_.size() < 2) {
        return;
    }

    bool use_default_dash_pattern = NeedsDefaultDashPattern();
    if (use_default_dash_pattern) {
        float length = 0.0F;
        for (int i = 0; i + 1 < boundary_line_.size(); ++i) {
            const glm::vec3 p1 = Position(boundary_line_[i].position());
            const glm::vec3 p2 = Position(boundary_line_[i + 1].position());
            if (IsFinite(p1) && IsFinite(p2)) {
                length += glm::distance(p1, p2);
            }
        }
        use_default_dash_pattern = std::isfinite(length) && length <= static_cast<float>(kMaxDefaultDashes) * kDefaultPatternLength;
    }
    float travelled_distance = 0.0F;

    for (int i = 0; i < boundary_line_.size() - 1; ++i) {
        const auto& point1 = boundary_line_[i];
        const auto& point2 = boundary_line_[i + 1];

        const glm::vec3 p1 = Position(point1.position());
        const glm::vec3 p2 = Position(point2.position());
        if (!IsFinite(p1) || !IsFinite(p2)) {
            continue;  // corrupt point: the segments to its neighbors are left out
        }
        const float segment_length = glm::distance(p1, p2);
        if (!std::isfinite(segment_length) || segment_length < kMinSegmentLength) {
            continue;
        }

        const float half_width1 = (point1.has_width() && point1.width() > 0.0 && std::isfinite(point1.width())) ? static_cast<float>(point1.width()) / 2.0F : kDefaultHalfWidth;
        const float half_width2 = (point2.has_width() && point2.width() > 0.0 && std::isfinite(point2.width())) ? static_cast<float>(point2.width()) / 2.0F : kDefaultHalfWidth;
        const float height1 = (point1.has_height() && point1.height() > 0.0 && std::isfinite(point1.height())) ? static_cast<float>(point1.height()) : 0.0F;
        const float height2 = (point2.has_height() && point2.height() > 0.0 && std::isfinite(point2.height())) ? static_cast<float>(point2.height()) : 0.0F;

        if (use_default_dash_pattern) {
            AppendDefaultDashSegments(vertices, p1, p2, half_width1, half_width2, height1, height2, travelled_distance);
        } else if (point1.dash() != osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP && point2.dash() != osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP) {
            AppendSegmentMesh(vertices, p1, p2, half_width1, half_width2, height1, height2);
        }

        travelled_distance += segment_length;
    }
}

std::vector<render::FlatVertex> LaneBoundaryTriangles(const osi3::GroundTruth& ground_truth) {
    std::vector<render::FlatVertex> triangles;
    std::vector<float> positions;
    for (const auto& osi_boundary : ground_truth.lane_boundary()) {
        const LaneBoundary boundary(osi_boundary);
        positions.clear();
        boundary.AppendMeshData(positions);
        const glm::vec3 color = boundary.GetColor();
        for (std::size_t i = 0; i + kFloatsPerVertex <= positions.size(); i += kFloatsPerVertex) {
            triangles.push_back(render::FlatVertex {glm::vec3(positions[i], positions[i + 1], positions[i + 2]), color});
        }
    }
    return triangles;
}

}  // namespace vecosim::visualization
