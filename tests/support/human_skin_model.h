// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_HUMAN_SKIN_MODEL_H_
#define VECOSIM_TESTS_SUPPORT_HUMAN_SKIN_MODEL_H_

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "assets/gltf_model.h"

/// A synthetic skinned model with the joint hierarchy and joint names of an OpenMATERIAL 3D 1.1 human, for the skinning tests.
namespace vecosim::test {

/// A joint of the synthetic human.
struct HumanBone {
    std::string name;               ///< Joint (node) name.
    glm::mat4 inverse_bind_matrix;  ///< Its inverse bind matrix (deliberately not a real inverse, to expose mix-ups).
    glm::mat4 local_matrix;         ///< Its local node transform.
    std::vector<int> children;      ///< Child joints (node indices).
    int parent = -1;                ///< Parent joint (node index), -1 for the root.
};

/// The joints; node index and joint index are equal.
inline const std::vector<HumanBone>& HumanBones() {
    static const std::vector<HumanBone> kBones {
        {"Root", glm::mat4(5.0F), glm::mat4(1.0F), {1}, -1},               // node 0
        {"Hip", glm::mat4(4.0F), glm::mat4(1.0F), {2, 3, 4}, 0},           // node 1
        {"Lower_Spine", glm::mat4(2.0F), glm::mat4(1.0F), {5}, 1},         // node 2
        {"Upper_Leg_Right", glm::mat4(1.0F), glm::mat4(1.0F), {6}, 1},     // node 3
        {"Upper_Leg_Left", glm::mat4(-1.0F), glm::mat4(1.0F), {7}, 1},     // node 4
        {"Upper_Spine", glm::mat4(8.0F), glm::mat4(1.0F), {8, 9, 10}, 2},  // node 5
        {"Lower_Leg_Right", glm::mat4(20.0F), glm::mat4(1.0F), {11}, 3},   // node 6
        {"Lower_Leg_Left", glm::mat4(-12.0F), glm::mat4(1.0F), {12}, 4},   // node 7
        {"Neck", glm::mat4(15.0F), glm::mat4(1.0F), {13}, 5},              // node 8
        {"Shoulder_Right", glm::mat4(14.0F), glm::mat4(1.0F), {14}, 5},    // node 9
        {"Shoulder_Left", glm::mat4(18.0F), glm::mat4(1.0F), {15}, 5},     // node 10
        {"Foot_Right", glm::mat4(1.0F), glm::mat4(1.0F), {}, 6},           // node 11
        {"Foot_Left", glm::mat4(1.0F), glm::mat4(1.0F), {}, 7},            // node 12
        {"Head", glm::mat4(1.0F), glm::mat4(1.0F), {}, 8},                 // node 13
        {"Upper_Arm_Right", glm::mat4(1.0F), glm::mat4(1.0F), {16}, 9},    // node 14
        {"Upper_Arm_Left", glm::mat4(1.0F), glm::mat4(1.0F), {17}, 10},    // node 15
        {"Lower_Arm_Right", glm::mat4(1.0F), glm::mat4(1.0F), {18}, 14},   // node 16
        {"Lower_Arm_Left", glm::mat4(1.0F), glm::mat4(1.0F), {19}, 15},    // node 17
        {"Hand_Right", glm::mat4(1.0F), glm::mat4(1.0F), {}, 16},          // node 18
        {"Hand_Left", glm::mat4(1.0F), glm::mat4(1.0F), {}, 17},           // node 19
    };
    return kBones;
}

/// @return The index of the joint with this name, or -1.
inline int HumanBoneIndex(const std::string& name) {
    const auto& bones = HumanBones();
    const auto found = std::find_if(bones.begin(), bones.end(), [&name](const HumanBone& bone) { return bone.name == name; });
    return found == bones.end() ? -1 : static_cast<int>(found - bones.begin());
}

/// A model with the joints as nodes (each with a matrix), one skin over all of them and its inverse bind matrices.
inline tinygltf::Model CreateOpenMaterialHumanModel() {
    tinygltf::Model model;
    tinygltf::Skin skin;
    std::vector<float> inverse_bind_values;
    const auto& bones = HumanBones();
    for (std::size_t i = 0; i < bones.size(); ++i) {
        tinygltf::Node node;
        node.name = bones[i].name;
        const float* local = glm::value_ptr(bones[i].local_matrix);
        node.matrix.assign(local, local + 16);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): 16 floats of a glm::mat4
        node.children = bones[i].children;
        model.nodes.push_back(node);
        skin.joints.push_back(static_cast<int>(i));
        const float* inverse_bind = glm::value_ptr(bones[i].inverse_bind_matrix);
        inverse_bind_values.insert(inverse_bind_values.end(), inverse_bind, inverse_bind + 16);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): as above
    }
    tinygltf::Buffer buffer;
    buffer.data.resize(inverse_bind_values.size() * sizeof(float));
    std::memcpy(buffer.data.data(), inverse_bind_values.data(), buffer.data.size());
    tinygltf::BufferView view;
    view.buffer = 0;
    view.byteLength = buffer.data.size();
    tinygltf::Accessor accessor;
    accessor.bufferView = 0;
    accessor.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    accessor.type = TINYGLTF_TYPE_MAT4;
    accessor.count = bones.size();
    skin.inverseBindMatrices = 0;
    model.buffers.push_back(buffer);
    model.bufferViews.push_back(view);
    model.accessors.push_back(accessor);
    model.skins.push_back(skin);
    tinygltf::Scene scene;
    scene.nodes = {0};
    model.scenes.push_back(scene);
    return model;
}

/// Joint matrices of the rest pose: global joint transform times inverse bind matrix.
inline std::vector<glm::mat4> ExpectedRestJointMatrices() {
    const auto& bones = HumanBones();
    std::vector<glm::mat4> joints(bones.size());
    std::vector<int> stack {0};
    while (!stack.empty()) {
        const int index = stack.back();
        stack.pop_back();
        const auto& bone = bones[static_cast<std::size_t>(index)];
        joints[static_cast<std::size_t>(index)] = bone.parent == -1 ? glm::mat4(1.0F) : joints[static_cast<std::size_t>(bone.parent)] * bone.local_matrix;
        stack.insert(stack.end(), bone.children.begin(), bone.children.end());
    }
    for (std::size_t i = 0; i < joints.size(); ++i) {
        joints[i] = joints[i] * bones[i].inverse_bind_matrix;
    }
    return joints;
}

/**
 * @brief Expected joint matrices after posing: joints with a pose get pose * inverse_bind_matrix; the excluded joints
 * and all joints below them (which have no pose either) follow their parents.
 * @param bones_to_exclude Joints without pose (their descendants have none either).
 * @param pose_of Pose of a joint in the model frame.
 */
inline std::vector<glm::mat4> ExpectedPosedJointMatrices(const std::vector<std::string>& bones_to_exclude, const std::function<glm::mat4(const std::string&)>& pose_of) {
    const auto& bones = HumanBones();
    std::vector<glm::mat4> joints = ExpectedRestJointMatrices();
    std::vector<std::pair<int, bool>> stack {{0, false}};
    while (!stack.empty()) {
        const auto [index, parent_excluded] = stack.back();
        stack.pop_back();
        const auto& bone = bones[static_cast<std::size_t>(index)];
        const bool excluded = parent_excluded || std::find(bones_to_exclude.begin(), bones_to_exclude.end(), bone.name) != bones_to_exclude.end();
        if (!excluded) {
            joints[static_cast<std::size_t>(index)] = pose_of(bone.name) * bone.inverse_bind_matrix;
        } else if (bone.parent != -1) {
            const auto parent = static_cast<std::size_t>(bone.parent);
            joints[static_cast<std::size_t>(index)] = joints[parent] * glm::inverse(bones[parent].inverse_bind_matrix) * bone.local_matrix * bone.inverse_bind_matrix;
        }
        for (const int child : bone.children) {
            stack.emplace_back(child, excluded);
        }
    }
    return joints;
}

/// @return True if all elements differ by at most 1e-5.
inline bool AreMatricesEqual(const glm::mat4& first, const glm::mat4& second) {
    constexpr float kEpsilon = 1e-5F;
    for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
            if (std::fabs(first[column][row] - second[column][row]) > kEpsilon) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_HUMAN_SKIN_MODEL_H_
