// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_MESH_INSTANCING_H_
#define VECOSIM_RENDER_MODEL_MESH_INSTANCING_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <tiny_gltf.h>

#include "render/culling/instance_clusters.h"
#include "render/culling/object_cull.h"
#include "render/model/node_transforms.h"

namespace vecosim::render {

/// A mesh referenced by at least this many nodes of a model is drawn with instancing.
inline constexpr std::size_t kMinInstancesForInstancing = 2;

/**
 * @brief The bounding box of a mesh in its own coordinates, from the POSITION accessor bounds of its primitives.
 *
 * glTF requires `min` and `max` on POSITION accessors. A primitive without them (or with normalized, i.e. quantized,
 * positions) makes the extent unknown.
 *
 * @param model The model.
 * @param mesh Index of the mesh.
 * @return The box, or no value if the mesh is invalid or its extent is unknown.
 */
std::optional<Aabb> MeshBounds(const tinygltf::Model& model, int mesh);

/**
 * @brief The instances of one mesh drawn with one instance buffer region.
 *
 * Instances whose transform mirrors the geometry need the opposite front face winding, so they form a group of their
 * own.
 */
struct InstanceGroup {
    int mesh = -1;                          ///< Index of the mesh.
    bool mirrored = false;                  ///< True if the transforms have a negative determinant.
    std::uint32_t buffer_offset = 0;        ///< Index of the group's first instance in the mesh's instance buffer.
    std::vector<glm::mat4> transforms;      ///< Node to model transforms, sorted by cluster.
    std::vector<InstanceCluster> clusters;  ///< Clusters in model coordinates, instance indices relative to the group.
};

/**
 * @brief How the mesh nodes of a model are drawn: one by one, or instanced per mesh.
 */
struct MeshDrawPlan {
    std::vector<std::size_t> single_nodes;         ///< Indices into the mesh nodes drawn one by one.
    std::vector<InstanceGroup> instance_groups;    ///< Groups of instanced meshes, ordered by mesh, then not mirrored before mirrored.
    std::vector<std::optional<Aabb>> node_bounds;  ///< Bounds of each mesh node in model coordinates (no value if unknown).
    std::optional<Aabb> model_bounds;              ///< Union of all node bounds; no value if any node's extent is unknown.
};

/**
 * @brief Decides which meshes of a model are drawn instanced and clusters their instances for culling.
 *
 * Meshes referenced by at least @p min_instances nodes are instanced; all others are drawn node by node. Animated and
 * skinned nodes (see MeshNodeInstance) are always drawn node by node and do not count as references. Nodes with a
 * degenerate transform (zero determinant) are invisible and dropped from instancing (the single path skips them when
 * drawing). Instances are clustered on the glTF ground plane (x and z) with kDefaultInstanceClusterCellSize.
 *
 * @param model The model.
 * @param mesh_nodes The mesh nodes of the model, see CollectMeshNodes().
 * @param min_instances Minimum number of nodes of a mesh to instance it.
 * @return The plan.
 */
MeshDrawPlan PlanMeshDraws(const tinygltf::Model& model, const std::vector<MeshNodeInstance>& mesh_nodes, std::size_t min_instances = kMinInstancesForInstancing);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_MESH_INSTANCING_H_
