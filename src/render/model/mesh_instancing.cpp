// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/mesh_instancing.h"

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

namespace vecosim::render {

namespace {

constexpr std::size_t kVec3Components = 3;

std::optional<Aabb> PositionBounds(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    const auto position = primitive.attributes.find("POSITION");
    if (position == primitive.attributes.end() || position->second < 0 || static_cast<std::size_t>(position->second) >= model.accessors.size()) {
        return std::nullopt;
    }
    const auto& accessor = model.accessors[static_cast<std::size_t>(position->second)];
    if (accessor.normalized || accessor.minValues.size() < kVec3Components || accessor.maxValues.size() < kVec3Components) {
        return std::nullopt;
    }
    Aabb bounds;
    for (std::size_t axis = 0; axis < kVec3Components; ++axis) {
        bounds.min[static_cast<glm::length_t>(axis)] = static_cast<float>(accessor.minValues[axis]);
        bounds.max[static_cast<glm::length_t>(axis)] = static_cast<float>(accessor.maxValues[axis]);
    }
    return bounds;
}

Aabb Union(const Aabb& lhs, const Aabb& rhs) { return {glm::min(lhs.min, rhs.min), glm::max(lhs.max, rhs.max)}; }

}  // namespace

std::optional<Aabb> MeshBounds(const tinygltf::Model& model, const int mesh) {
    if (mesh < 0 || static_cast<std::size_t>(mesh) >= model.meshes.size()) {
        return std::nullopt;
    }
    std::optional<Aabb> bounds;
    for (const auto& primitive : model.meshes[static_cast<std::size_t>(mesh)].primitives) {
        const auto primitive_bounds = PositionBounds(model, primitive);
        if (!primitive_bounds) {
            return std::nullopt;
        }
        bounds = bounds ? Union(*bounds, *primitive_bounds) : *primitive_bounds;
    }
    return bounds;
}

MeshDrawPlan PlanMeshDraws(const tinygltf::Model& model, const std::vector<MeshNodeInstance>& mesh_nodes, const std::size_t min_instances) {
    MeshDrawPlan plan;
    std::map<int, std::optional<Aabb>> mesh_bounds;
    std::map<int, std::vector<std::size_t>> nodes_of_mesh;
    plan.node_bounds.reserve(mesh_nodes.size());
    bool all_bounded = true;
    for (std::size_t i = 0; i < mesh_nodes.size(); ++i) {
        const auto& node = mesh_nodes[i];
        auto known = mesh_bounds.find(node.mesh);
        if (known == mesh_bounds.end()) {
            known = mesh_bounds.emplace(node.mesh, MeshBounds(model, node.mesh)).first;
        }
        std::optional<Aabb> bounds;
        if (known->second) {
            const auto [min, max] = TransformAabb(known->second->min, known->second->max, node.model_from_node);
            bounds = Aabb {min, max};
            plan.model_bounds = plan.model_bounds ? Union(*plan.model_bounds, *bounds) : *bounds;
        } else {
            all_bounded = false;
        }
        plan.node_bounds.push_back(bounds);
        if (node.animated || node.skinned) {
            plan.single_nodes.push_back(i);  // transformed per draw: cannot live in a static instance buffer
        } else {
            nodes_of_mesh[node.mesh].push_back(i);
        }
    }
    if (!all_bounded) {
        plan.model_bounds.reset();
    }

    const glm::vec3 unknown(std::numeric_limits<float>::quiet_NaN());
    for (const auto& [mesh, nodes] : nodes_of_mesh) {
        if (nodes.size() < std::max<std::size_t>(min_instances, 1)) {
            plan.single_nodes.insert(plan.single_nodes.end(), nodes.begin(), nodes.end());
            continue;
        }
        std::vector<glm::mat4> upright;
        std::vector<glm::mat4> mirrored;
        for (const std::size_t index : nodes) {
            const glm::mat4& transform = mesh_nodes[index].model_from_node;
            const float determinant = glm::determinant(transform);
            if (determinant > 0.0F) {
                upright.push_back(transform);
            } else if (determinant < 0.0F) {
                mirrored.push_back(transform);
            }
        }
        const auto& bounds = mesh_bounds.at(mesh);
        const glm::vec3 local_min = bounds ? bounds->min : unknown;
        const glm::vec3 local_max = bounds ? bounds->max : unknown;
        std::uint32_t offset = 0;
        for (auto* transforms : {&upright, &mirrored}) {
            if (transforms->empty()) {
                continue;
            }
            ClusteredInstances clustered = ClusterInstances(std::move(*transforms), local_min, local_max, kDefaultInstanceClusterCellSize);
            InstanceGroup group;
            group.mesh = mesh;
            group.mirrored = transforms == &mirrored;
            group.buffer_offset = offset;
            offset += static_cast<std::uint32_t>(clustered.transforms.size());
            group.transforms = std::move(clustered.transforms);
            group.clusters = std::move(clustered.clusters);
            plan.instance_groups.push_back(std::move(group));
        }
    }
    std::sort(plan.single_nodes.begin(), plan.single_nodes.end());
    return plan;
}

}  // namespace vecosim::render
