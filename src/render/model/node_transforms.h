// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_NODE_TRANSFORMS_H_
#define VECOSIM_RENDER_MODEL_NODE_TRANSFORMS_H_

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>
#include <tiny_gltf.h>

#include "render/model/model_pose.h"

namespace vecosim::render {

/**
 * @brief One occurrence of a mesh in the node hierarchy of a glTF model.
 */
struct MeshNodeInstance {
    int node = -1;                     ///< Index of the node.
    int mesh = -1;                     ///< Index of the mesh the node references.
    glm::mat4 model_from_node {1.0F};  ///< Accumulated transform from the node to the model root.
    bool animated = false;             ///< The node or one of its ancestors is animatable: its transform can change per draw.
    bool skinned = false;              ///< The node has a skin: its mesh is deformed by joint matrices.
    std::vector<int> path;             ///< Only for animated nodes: the node indices from the scene root down to the node.
};

/**
 * @brief Transform of a node relative to its parent.
 *
 * Uses the node's matrix if present, otherwise T * R * S from translation, rotation (quaternion x, y, z, w) and scale.
 *
 * @param node The node.
 * @return The local transform.
 */
glm::mat4 NodeLocalMatrix(const tinygltf::Node& node);

/**
 * @brief The scene of a model that is drawn: the default scene, else the first one.
 * @param model The model.
 * @return The scene index, or -1 if the model has no (valid) scene.
 */
int SceneToDraw(const tinygltf::Model& model);

/**
 * @brief Collects all mesh nodes of the scene to draw, with their transforms relative to the model root.
 *
 * Traverses the node hierarchy depth first. Invalid node or mesh indices are skipped, and a node is not entered
 * twice on one path, so malformed files with cycles terminate. Hierarchies deeper than 256 levels are cut off and at
 * most one million instances are collected.
 *
 * @param model The model.
 * @param animatable_nodes Per node index: true if a ModelPose may override the node's transform. Mesh nodes
 *   at or below such a node are marked animated and get their path. Missing entries count as false.
 * @return The mesh nodes in traversal order.
 */
std::vector<MeshNodeInstance> CollectMeshNodes(const tinygltf::Model& model, const std::vector<bool>& animatable_nodes = {});

/**
 * @brief The transform of a node relative to the model root, with node overrides applied.
 *
 * Walks the path from the scene root down: each node's local transform is applied to the accumulated transform, then
 * the node's override, if any (multiplied from the right, or replacing the accumulated transform). The first override
 * of a node counts.
 *
 * @param model The model.
 * @param path Node indices from the scene root down to the node (see MeshNodeInstance::path).
 * @param overrides The overrides of the draw.
 * @return The transform from the node to the model root.
 */
glm::mat4 PosedModelFromNode(const tinygltf::Model& model, const std::vector<int>& path, const std::vector<NodeOverride>& overrides);

/**
 * @brief Where the joint matrices of each skin start in ModelPose::joint_matrices.
 * @param model The model.
 * @return One offset per skin, followed by the total number of joints of all skins.
 */
std::vector<std::size_t> SkinJointOffsets(const tinygltf::Model& model);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_NODE_TRANSFORMS_H_
