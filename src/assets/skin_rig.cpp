// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/skin_rig.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <map>
#include <string>
#include <utility>

#include "assets/gltf_bounds.h"

namespace vecosim::assets {

namespace {

constexpr std::size_t kMatrixElements = 16;
constexpr std::size_t kMatrixBytes = kMatrixElements * sizeof(float);

bool IsValidNode(const tinygltf::Model& model, const int node) { return node >= 0 && static_cast<std::size_t>(node) < model.nodes.size(); }

/// Global transform of every node, accumulated from the roots of all scenes (identity for nodes outside them).
std::vector<glm::mat4> GlobalNodeMatrices(const tinygltf::Model& model) {
    std::vector<glm::mat4> global(model.nodes.size(), glm::mat4(1.0F));
    std::vector<bool> visited(model.nodes.size(), false);
    for (const auto& scene : model.scenes) {
        std::vector<std::pair<int, glm::mat4>> pending;
        pending.reserve(scene.nodes.size());
        for (const int root : scene.nodes) {
            pending.emplace_back(root, glm::mat4(1.0F));
        }
        std::fill(visited.begin(), visited.end(), false);
        while (!pending.empty()) {
            const auto [node, parent] = pending.back();
            pending.pop_back();
            if (!IsValidNode(model, node) || visited[static_cast<std::size_t>(node)]) {
                continue;  // invalid index or a cycle (or a node shared by several parents) in a malformed file
            }
            visited[static_cast<std::size_t>(node)] = true;
            const auto& gltf_node = model.nodes[static_cast<std::size_t>(node)];
            const glm::mat4 transform = NodeTransform(gltf_node, parent);
            global[static_cast<std::size_t>(node)] = transform;
            for (const int child : gltf_node.children) {
                pending.emplace_back(child, transform);
            }
        }
    }
    return global;
}

/// Reads the inverse bind matrices of a skin; no value if they are invalid.
std::optional<std::vector<glm::mat4>> ReadInverseBindMatrices(const tinygltf::Model& model, const tinygltf::Skin& skin) {
    const std::size_t joint_count = skin.joints.size();
    if (skin.inverseBindMatrices < 0) {
        return std::vector<glm::mat4>(joint_count, glm::mat4(1.0F));
    }
    if (static_cast<std::size_t>(skin.inverseBindMatrices) >= model.accessors.size()) {
        return std::nullopt;
    }
    const auto& accessor = model.accessors[static_cast<std::size_t>(skin.inverseBindMatrices)];
    if (accessor.type != TINYGLTF_TYPE_MAT4 || accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT || accessor.count < joint_count || accessor.bufferView < 0 ||
        static_cast<std::size_t>(accessor.bufferView) >= model.bufferViews.size()) {
        return std::nullopt;
    }
    const auto& view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
    if (view.buffer < 0 || static_cast<std::size_t>(view.buffer) >= model.buffers.size()) {
        return std::nullopt;
    }
    const auto& data = model.buffers[static_cast<std::size_t>(view.buffer)].data;
    const std::size_t stride = view.byteStride > 0 ? view.byteStride : kMatrixBytes;
    const std::size_t start = view.byteOffset + accessor.byteOffset;
    std::vector<glm::mat4> matrices(joint_count, glm::mat4(1.0F));
    for (std::size_t i = 0; i < joint_count; ++i) {
        const std::size_t offset = start + (i * stride);
        if (offset + kMatrixBytes > data.size() || offset + kMatrixBytes > view.byteOffset + view.byteLength) {
            return std::nullopt;
        }
        std::array<float, kMatrixElements> values {};
        std::memcpy(values.data(), &data[offset], kMatrixBytes);
        for (glm::length_t column = 0; column < 4; ++column) {
            for (glm::length_t row = 0; row < 4; ++row) {
                matrices[i][column][row] = values[(static_cast<std::size_t>(column) * 4) + static_cast<std::size_t>(row)];
            }
        }
    }
    return matrices;
}

}  // namespace

std::vector<SkinRig> LoadSkinRigs(const tinygltf::Model& model, std::vector<std::string>* warnings) {
    std::vector<SkinRig> rigs;
    if (model.skins.empty()) {
        return rigs;
    }
    const std::vector<glm::mat4> global = GlobalNodeMatrices(model);
    rigs.reserve(model.skins.size());
    for (std::size_t skin_index = 0; skin_index < model.skins.size(); ++skin_index) {
        const auto& skin = model.skins[skin_index];
        SkinRig rig;
        rig.joints = skin.joints;
        auto inverse_bind_matrices = ReadInverseBindMatrices(model, skin);
        if (!inverse_bind_matrices) {
            if (warnings != nullptr) {
                warnings->push_back("skin " + std::to_string(skin_index) + " has invalid inverse bind matrices; it is drawn as if its joints were not moved");
            }
            inverse_bind_matrices = std::vector<glm::mat4>(skin.joints.size(), glm::mat4(1.0F));
        }
        rig.inverse_bind_matrices = std::move(*inverse_bind_matrices);
        rig.bind_matrices.reserve(rig.inverse_bind_matrices.size());
        for (const auto& inverse_bind_matrix : rig.inverse_bind_matrices) {
            rig.bind_matrices.push_back(glm::inverse(inverse_bind_matrix));
        }

        std::map<int, int> joint_of_node;
        for (std::size_t joint = 0; joint < skin.joints.size(); ++joint) {
            joint_of_node.emplace(skin.joints[joint], static_cast<int>(joint));
        }
        rig.joint_names.resize(skin.joints.size());
        rig.rest_joint_matrices.resize(skin.joints.size(), glm::mat4(1.0F));
        rig.joint_children.resize(skin.joints.size());
        for (std::size_t joint = 0; joint < skin.joints.size(); ++joint) {
            const int node = skin.joints[joint];
            if (!IsValidNode(model, node)) {
                continue;
            }
            const auto& gltf_node = model.nodes[static_cast<std::size_t>(node)];
            rig.joint_names[joint] = gltf_node.name;
            rig.rest_joint_matrices[joint] = global[static_cast<std::size_t>(node)] * rig.inverse_bind_matrices[joint];
            for (const int child : gltf_node.children) {
                if (const auto found = joint_of_node.find(child); found != joint_of_node.end()) {
                    rig.joint_children[joint].push_back(found->second);
                }
            }
        }
        rigs.push_back(std::move(rig));
    }
    return rigs;
}

std::vector<glm::mat4> PoseJointMatrices(const SkinRig& rig, const tinygltf::Model& model, const std::vector<std::optional<glm::mat4>>& joint_poses) {
    std::vector<glm::mat4> matrices = rig.rest_joint_matrices;
    if (matrices.empty()) {
        return matrices;
    }
    const auto pose_of = [&joint_poses](const std::size_t joint) -> const std::optional<glm::mat4>& {
        static const std::optional<glm::mat4> kNoPose;
        return joint < joint_poses.size() ? joint_poses[joint] : kNoPose;
    };
    constexpr int kNoParent = -1;
    std::vector<bool> visited(matrices.size(), false);
    std::vector<std::pair<int, int>> pending {{0, kNoParent}};  // joint, parent joint
    while (!pending.empty()) {
        const auto [joint, parent] = pending.back();
        pending.pop_back();
        const auto index = static_cast<std::size_t>(joint);
        if (visited[index]) {
            continue;  // a joint listed as child of several joints in a malformed file
        }
        visited[index] = true;
        if (const auto& pose = pose_of(index)) {
            matrices[index] = *pose * rig.inverse_bind_matrices[index];
        } else if (parent != kNoParent && IsValidNode(model, rig.joints[index])) {
            const auto parent_index = static_cast<std::size_t>(parent);
            const glm::mat4 parent_global = matrices[parent_index] * rig.bind_matrices[parent_index];
            const glm::mat4 local = NodeTransform(model.nodes[static_cast<std::size_t>(rig.joints[index])], glm::mat4(1.0F));
            matrices[index] = parent_global * local * rig.inverse_bind_matrices[index];
        }
        // Pushed in reverse, so that children are visited in node order.
        const auto& children = rig.joint_children[index];
        for (auto child = children.rbegin(); child != children.rend(); ++child) {
            pending.emplace_back(*child, joint);
        }
    }
    return matrices;
}

}  // namespace vecosim::assets
