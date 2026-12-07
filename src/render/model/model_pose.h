// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_MODEL_POSE_H_
#define VECOSIM_RENDER_MODEL_MODEL_POSE_H_

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::render {

/// How a NodeOverride changes the transform of its node.
enum class NodeOverrideMode : std::uint8_t {
    kMultiply,  ///< The node's model transform (parents and own local transform) is multiplied by the matrix from the right.
    kReplace    ///< The node's model transform is replaced by the matrix; the transforms of its parents are ignored.
};

/**
 * @brief A per-draw change of one node's transform, e.g. a turned or spinning wheel.
 *
 * The node's descendants follow it: their local transforms are applied on top of the changed transform.
 */
struct NodeOverride {
    int node = -1;                                        ///< Index of the node in the glTF model.
    NodeOverrideMode mode = NodeOverrideMode::kMultiply;  ///< How the matrix is applied.
    glm::mat4 matrix {1.0F};                              ///< The matrix, in the model's glTF frame.
};

/**
 * @brief The animation state of one drawn model: moved nodes and posed skins.
 *
 * Only nodes the GpuModel was created as animatable for (see GpuModel::Create()) can be overridden; overrides of other
 * nodes are ignored.
 */
struct ModelPose {
    std::vector<NodeOverride> node_overrides;  ///< Changed node transforms.

    /// Joint matrices of all skins of the model, concatenated in skin order (see SkinJointOffsets()), in the model's
    /// glTF frame. Empty to draw skinned meshes without skinning, in the transform of their node; with too few matrices
    /// the skins are not applied either.
    std::vector<glm::mat4> joint_matrices;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_MODEL_POSE_H_
