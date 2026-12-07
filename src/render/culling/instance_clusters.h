// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_CULLING_INSTANCE_CLUSTERS_H_
#define VECOSIM_RENDER_CULLING_INSTANCE_CLUSTERS_H_

#include <cstdint>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "render/culling/frustum.h"

namespace vecosim::render {

/// Edge length in meters of the ground grid cells that the instances of a batch are clustered into.
inline constexpr float kDefaultInstanceClusterCellSize = 32.0F;

/**
 * @brief A run of consecutive instances of a batch that lie in the same ground grid cell.
 *
 * A batch is culled cluster by cluster rather than as a whole: the bounding box of every instance of
 * a mesh scattered across the map, grass for example, covers the whole map and is therefore always in
 * view, even though most of the instances are behind the camera.
 */
struct InstanceCluster {
    std::uint32_t first_instance = 0;  ///< Index of the first instance of the cluster in the batch.
    std::uint32_t instance_count = 0;  ///< Number of consecutive instances in the cluster.
    glm::vec3 aabb_min {0.0F};         ///< Bounding box minimum of all instances of the cluster, in the space the instance transforms map into.
    glm::vec3 aabb_max {0.0F};         ///< Bounding box maximum of all instances of the cluster, in the space the instance transforms map into.
};

/**
 * @brief A run of consecutive instances to draw with one instanced draw call.
 */
struct InstanceRange {
    std::uint32_t first_instance = 0;  ///< Index of the first instance to draw.
    std::uint32_t instance_count = 0;  ///< Number of instances to draw.

    /**
     * @brief Compares two ranges member by member.
     * @param other The range to compare with.
     * @return True if both ranges cover the same instances.
     */
    bool operator==(const InstanceRange& other) const { return first_instance == other.first_instance && instance_count == other.instance_count; }
};

/**
 * @brief The instances of a batch, reordered so that every cluster is a contiguous run.
 */
struct ClusteredInstances {
    std::vector<glm::mat4> transforms;      ///< The instance transforms, sorted by cluster.
    std::vector<InstanceCluster> clusters;  ///< The clusters, in the order of the transforms.
};

/**
 * @brief Transforms a local-space bounding box into the target space of a transform.
 *
 * @param local_min The local-space minimum corner.
 * @param local_max The local-space maximum corner.
 * @param transform The transform from local to target space.
 * @return The {min, max} corners of the box enclosing all eight transformed corners.
 */
[[nodiscard]] std::pair<glm::vec3, glm::vec3> TransformAabb(const glm::vec3& local_min, const glm::vec3& local_max, const glm::mat4& transform);

/**
 * @brief Groups the instances of one geometry into clusters by the ground grid cell they lie in.
 *
 * An instance belongs to the cell that the center of its bounding box falls into. Only the ground
 * plane of the glTF model frame (x and z; glTF is y up) is partitioned, since scenes extend along the
 * ground and hardly upwards. Cells are ordered row by row, so the clusters of neighboring cells, which tend to be
 * visible together, end up next to each other and their draw calls can be merged. An instance whose
 * transform is not finite is kept in a cluster of its own.
 *
 * @param transforms The transforms of the instances (geometry space to cluster space, e.g. node to model).
 * @param local_min The local-space bounding box minimum of the geometry.
 * @param local_max The local-space bounding box maximum of the geometry.
 * @param cell_size Edge length of a grid cell; zero, a negative or a non-finite value puts all instances into one cluster.
 * @return The reordered transforms and their clusters; no clusters if there are no transforms.
 */
[[nodiscard]] ClusteredInstances ClusterInstances(std::vector<glm::mat4> transforms, const glm::vec3& local_min, const glm::vec3& local_max, float cell_size);

/**
 * @brief Selects the instances of the clusters that intersect a frustum.
 *
 * Clusters that are adjacent in the batch and both visible are merged into one range, so that each
 * range costs one draw call. A cluster with a non-finite bounding box cannot be proven to be
 * invisible and is always selected.
 *
 * @param clusters The clusters of a batch, in instance order.
 * @param frustum The frustum to test against.
 * @return The ranges of instances to draw, in instance order.
 */
[[nodiscard]] std::vector<InstanceRange> VisibleInstanceRanges(const std::vector<InstanceCluster>& clusters, const Frustum& frustum);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_CULLING_INSTANCE_CLUSTERS_H_
