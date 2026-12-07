// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/instance_clusters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>

namespace vecosim::render {

namespace {

/// The ground grid cell an instance lies in.
struct CellKey {
    bool non_finite = false;  ///< True for instances whose position is not finite; these sort last.
    std::int64_t x = 0;       ///< Cell index along the x axis.
    std::int64_t z = 0;       ///< Cell index along the z axis.

    bool operator<(const CellKey& other) const { return std::tie(non_finite, x, z) < std::tie(other.non_finite, other.x, other.z); }

    bool operator==(const CellKey& other) const { return std::tie(non_finite, x, z) == std::tie(other.non_finite, other.x, other.z); }
};

/// Bound on a cell index, far beyond any real scene, that keeps the conversion to an integer defined.
constexpr double kMaxCellIndex = 1.0e15;

std::int64_t CellIndex(const float coordinate, const float cell_size) {
    const double index = std::floor(static_cast<double>(coordinate) / static_cast<double>(cell_size));
    return static_cast<std::int64_t>(std::clamp(index, -kMaxCellIndex, kMaxCellIndex));
}

bool IsFinite(const glm::vec3& vector) { return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z); }

bool IsFinite(const glm::mat4& matrix) {
    for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
            if (!std::isfinite(matrix[column][row])) {
                return false;
            }
        }
    }
    return true;
}

/// Where a box whose extent cannot be determined is recorded: NaN never compares, so it reads as unbounded.
constexpr float kUnbounded = std::numeric_limits<float>::quiet_NaN();

CellKey CellOf(const bool finite, const glm::vec3& center, const float cell_size, const bool partition) {
    if (!finite) {
        return {true, 0, 0};
    }
    if (!partition) {
        return {};
    }
    return {false, CellIndex(center.x, cell_size), CellIndex(center.z, cell_size)};
}

}  // namespace

std::pair<glm::vec3, glm::vec3> TransformAabb(const glm::vec3& local_min, const glm::vec3& local_max, const glm::mat4& transform) {
    constexpr float kInf = std::numeric_limits<float>::max();
    glm::vec3 world_min(kInf);
    glm::vec3 world_max(-kInf);

    const std::array<glm::vec3, 8> corners = {{
        {local_min.x, local_min.y, local_min.z},
        {local_max.x, local_min.y, local_min.z},
        {local_min.x, local_max.y, local_min.z},
        {local_max.x, local_max.y, local_min.z},
        {local_min.x, local_min.y, local_max.z},
        {local_max.x, local_min.y, local_max.z},
        {local_min.x, local_max.y, local_max.z},
        {local_max.x, local_max.y, local_max.z},
    }};

    for (const auto& corner : corners) {
        const auto world_corner = glm::vec3(transform * glm::vec4(corner, 1.0F));
        world_min = glm::min(world_min, world_corner);
        world_max = glm::max(world_max, world_corner);
    }
    return {world_min, world_max};
}

ClusteredInstances ClusterInstances(std::vector<glm::mat4> transforms, const glm::vec3& local_min, const glm::vec3& local_max, const float cell_size) {
    ClusteredInstances result;
    if (transforms.empty()) {
        return result;
    }

    struct Placed {
        CellKey cell;
        std::pair<glm::vec3, glm::vec3> aabb;
        std::size_t index;
    };

    const bool partition = std::isfinite(cell_size) && cell_size > 0.0F;
    const bool finite_geometry = IsFinite(local_min) && IsFinite(local_max);
    std::vector<Placed> placed;
    placed.reserve(transforms.size());
    for (std::size_t i = 0; i < transforms.size(); ++i) {
        const auto aabb = TransformAabb(local_min, local_max, transforms[i]);
        // Halving the extent rather than the sum keeps the center finite for boxes near the float limit.
        const glm::vec3 center = aabb.first + (0.5F * (aabb.second - aabb.first));
        const bool finite = finite_geometry && IsFinite(transforms[i]) && IsFinite(center);
        placed.push_back({CellOf(finite, center, cell_size, partition), aabb, i});
    }
    // Stable, so that instances keep the order they came in within their cell, which keeps the result deterministic.
    std::stable_sort(placed.begin(), placed.end(), [](const Placed& lhs, const Placed& rhs) { return lhs.cell < rhs.cell; });

    result.transforms.reserve(transforms.size());
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const auto& instance = placed[i];
        if (i == 0 || !(instance.cell == placed[i - 1].cell)) {
            InstanceCluster cluster;
            cluster.first_instance = static_cast<std::uint32_t>(i);
            cluster.aabb_min = instance.aabb.first;
            cluster.aabb_max = instance.aabb.second;
            result.clusters.push_back(cluster);
        }
        auto& cluster = result.clusters.back();
        ++cluster.instance_count;
        if (instance.cell.non_finite) {
            cluster.aabb_min = cluster.aabb_max = glm::vec3(kUnbounded);
        } else {
            cluster.aabb_min = glm::min(cluster.aabb_min, instance.aabb.first);
            cluster.aabb_max = glm::max(cluster.aabb_max, instance.aabb.second);
        }
        result.transforms.push_back(transforms[instance.index]);
    }
    return result;
}

std::vector<InstanceRange> VisibleInstanceRanges(const std::vector<InstanceCluster>& clusters, const Frustum& frustum) {
    std::vector<InstanceRange> ranges;
    for (const auto& cluster : clusters) {
        const bool bounded = IsFinite(cluster.aabb_min) && IsFinite(cluster.aabb_max);
        if (bounded && !frustum.IntersectsAabb(cluster.aabb_min, cluster.aabb_max)) {
            continue;
        }
        if (!ranges.empty() && ranges.back().first_instance + ranges.back().instance_count == cluster.first_instance) {
            ranges.back().instance_count += cluster.instance_count;
        } else {
            ranges.push_back({cluster.first_instance, cluster.instance_count});
        }
    }
    return ranges;
}

}  // namespace vecosim::render
