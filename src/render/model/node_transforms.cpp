// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/node_transforms.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace vecosim::render {

namespace {

constexpr std::size_t kMatrixElements = 16;
constexpr std::size_t kVectorElements = 3;
constexpr std::size_t kQuaternionElements = 4;
/// Deeper hierarchies are cut off, so that malformed files cannot exhaust the stack.
constexpr int kMaxDepth = 256;
/// Mesh instances beyond this number are dropped; protects against files that share children exponentially often.
constexpr std::size_t kMaxInstances = 1000000;

/// State of one traversal of the node hierarchy.
struct Traversal {
    const tinygltf::Model* model = nullptr;
    const std::vector<bool>* animatable_nodes = nullptr;
    std::vector<bool> on_path;
    std::vector<int> path;
    std::vector<MeshNodeInstance> instances;
};

bool IsAnimatable(const std::vector<bool>& animatable_nodes, const std::size_t node) { return node < animatable_nodes.size() && animatable_nodes[node]; }

void Traverse(Traversal& traversal, const int node_index, const glm::mat4& parent_matrix, const int depth, const bool parent_animated) {
    const auto& model = *traversal.model;
    if (node_index < 0 || static_cast<std::size_t>(node_index) >= model.nodes.size() || depth > kMaxDepth || traversal.instances.size() >= kMaxInstances) {
        return;
    }
    const auto index = static_cast<std::size_t>(node_index);
    if (traversal.on_path[index]) {
        return;  // cycle in a malformed file
    }
    traversal.on_path[index] = true;
    traversal.path.push_back(node_index);

    const auto& node = model.nodes[index];
    const glm::mat4 model_from_node = parent_matrix * NodeLocalMatrix(node);
    const bool animated = parent_animated || IsAnimatable(*traversal.animatable_nodes, index);
    if (node.mesh >= 0 && static_cast<std::size_t>(node.mesh) < model.meshes.size()) {
        MeshNodeInstance instance {node_index, node.mesh, model_from_node, animated, node.skin >= 0, {}};
        if (animated) {
            instance.path = traversal.path;
        }
        traversal.instances.push_back(std::move(instance));
    }
    for (const int child : node.children) {
        Traverse(traversal, child, model_from_node, depth + 1, animated);
    }
    traversal.path.pop_back();
    traversal.on_path[index] = false;
}

}  // namespace

glm::mat4 NodeLocalMatrix(const tinygltf::Node& node) {
    // https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#transformations
    if (node.matrix.size() == kMatrixElements) {
        glm::mat4 matrix(1.0F);
        for (glm::length_t column = 0; column < 4; ++column) {
            for (glm::length_t row = 0; row < 4; ++row) {
                matrix[column][row] = static_cast<float>(node.matrix[(static_cast<std::size_t>(column) * 4) + static_cast<std::size_t>(row)]);
            }
        }
        return matrix;
    }
    glm::mat4 matrix(1.0F);
    if (node.translation.size() == kVectorElements) {
        matrix = glm::translate(matrix, glm::vec3(static_cast<float>(node.translation[0]), static_cast<float>(node.translation[1]), static_cast<float>(node.translation[2])));
    }
    if (node.rotation.size() == kQuaternionElements) {
        // glTF stores x, y, z, w; the glm constructor takes w, x, y, z.
        const glm::quat rotation(static_cast<float>(node.rotation[3]), static_cast<float>(node.rotation[0]), static_cast<float>(node.rotation[1]),
                                 static_cast<float>(node.rotation[2]));
        matrix = matrix * glm::mat4_cast(rotation);
    }
    if (node.scale.size() == kVectorElements) {
        matrix = glm::scale(matrix, glm::vec3(static_cast<float>(node.scale[0]), static_cast<float>(node.scale[1]), static_cast<float>(node.scale[2])));
    }
    return matrix;
}

int SceneToDraw(const tinygltf::Model& model) {
    if (model.defaultScene >= 0 && static_cast<std::size_t>(model.defaultScene) < model.scenes.size()) {
        return model.defaultScene;
    }
    return model.scenes.empty() ? -1 : 0;
}

std::vector<MeshNodeInstance> CollectMeshNodes(const tinygltf::Model& model, const std::vector<bool>& animatable_nodes) {
    const int scene = SceneToDraw(model);
    if (scene < 0) {
        return {};
    }
    Traversal traversal {&model, &animatable_nodes, std::vector<bool>(model.nodes.size(), false), {}, {}};
    for (const int root : model.scenes[static_cast<std::size_t>(scene)].nodes) {
        Traverse(traversal, root, glm::mat4(1.0F), 0, false);
    }
    return std::move(traversal.instances);
}

glm::mat4 PosedModelFromNode(const tinygltf::Model& model, const std::vector<int>& path, const std::vector<NodeOverride>& overrides) {
    glm::mat4 model_from_node(1.0F);
    for (const int node : path) {
        if (node < 0 || static_cast<std::size_t>(node) >= model.nodes.size()) {
            continue;
        }
        model_from_node = model_from_node * NodeLocalMatrix(model.nodes[static_cast<std::size_t>(node)]);
        const auto override_of_node = std::find_if(overrides.begin(), overrides.end(), [node](const NodeOverride& entry) { return entry.node == node; });
        if (override_of_node == overrides.end()) {
            continue;
        }
        model_from_node = override_of_node->mode == NodeOverrideMode::kReplace ? override_of_node->matrix : model_from_node * override_of_node->matrix;
    }
    return model_from_node;
}

std::vector<std::size_t> SkinJointOffsets(const tinygltf::Model& model) {
    std::vector<std::size_t> offsets;
    offsets.reserve(model.skins.size() + 1);
    std::size_t total = 0;
    for (const auto& skin : model.skins) {
        offsets.push_back(total);
        total += skin.joints.size();
    }
    offsets.push_back(total);
    return offsets;
}

}  // namespace vecosim::render
