// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_SKIN_RIG_H_
#define VECOSIM_ASSETS_SKIN_RIG_H_

#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "assets/gltf_model.h"

namespace vecosim::assets {

/**
 * @brief The joints of one glTF skin with the data to pose them on the CPU.
 *
 * A joint matrix maps a vertex from the bind pose of the skinned mesh to its posed position, both in the model's glTF
 * frame: joint_matrix = global(joint node) * inverse_bind_matrix. The vertex shader blends the joint matrices of a
 * vertex by its weights; the skinned mesh is then placed with the model matrix of the object, not with the transform
 * of its node (glTF 2.0, "Skins").
 */
struct SkinRig {
    std::vector<int> joints;                       ///< Node index of each joint, in the order of the skin.
    std::vector<std::string> joint_names;          ///< Node name of each joint.
    std::vector<glm::mat4> inverse_bind_matrices;  ///< Inverse bind matrix of each joint.
    std::vector<glm::mat4> bind_matrices;          ///< Inverse of each inverse bind matrix (the joint's bind pose).
    std::vector<glm::mat4> rest_joint_matrices;    ///< Joint matrices of the rest pose (the node transforms of the file).
    std::vector<std::vector<int>> joint_children;  ///< Child joints of each joint (joint indices), in node child order.
};

/**
 * @brief Reads the skins of a model and computes the joint matrices of their rest pose.
 *
 * The global node transforms are accumulated from the roots of all scenes; joints outside every scene count as
 * placed at the model origin (identity). A skin without inverse bind matrices uses identity matrices (glTF 2.0); one whose inverse bind
 * matrices cannot be read (invalid accessor, too few elements) uses identities as well and adds a warning. Joints with
 * invalid node indices are kept with identity matrices, so that the joint indices of the vertices stay valid.
 *
 * @param model The glTF model.
 * @param warnings Receives a message per skin that could not be read completely; may be nullptr.
 * @return One rig per skin of the model, in skin order.
 */
std::vector<SkinRig> LoadSkinRigs(const tinygltf::Model& model, std::vector<std::string>* warnings = nullptr);

/**
 * @brief Poses the joints of a skin, starting from given joint poses.
 *
 * Walks the joint hierarchy depth first from the first joint (the skeleton root, as OpenMATERIAL 3D human models
 * have it). A joint with a pose gets pose * inverse_bind_matrix. A joint without one follows its parent joint with the
 * local transform of its node: parent_joint_matrix * inverse(parent_inverse_bind_matrix) * local * inverse_bind_matrix.
 * The first joint without a pose, and joints that the walk does not reach, keep their rest pose. Only children that are
 * joints of this skin are followed.
 *
 * @param rig The skin.
 * @param model The glTF model of the skin (for the local node transforms).
 * @param joint_poses Pose of each joint in the model's glTF frame (the transform from joint space to model space), or
 *   no value to derive it from the parent. Missing entries count as no value.
 * @return The joint matrices, one per joint of the skin.
 */
std::vector<glm::mat4> PoseJointMatrices(const SkinRig& rig, const tinygltf::Model& model, const std::vector<std::optional<glm::mat4>>& joint_poses);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_SKIN_RIG_H_
