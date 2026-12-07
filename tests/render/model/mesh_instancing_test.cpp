// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/mesh_instancing.h"

#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

/// Adds a POSITION accessor with the given bounds (no data needed for the bounds) and a mesh with one primitive using
/// it; returns the mesh index.
int AddBoxMesh(tinygltf::Model& model, const glm::vec3& min, const glm::vec3& max) {
    tinygltf::Accessor accessor;
    accessor.type = TINYGLTF_TYPE_VEC3;
    accessor.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    accessor.count = 8;
    accessor.minValues = {min.x, min.y, min.z};
    accessor.maxValues = {max.x, max.y, max.z};
    model.accessors.push_back(accessor);
    tinygltf::Primitive primitive;
    primitive.attributes["POSITION"] = static_cast<int>(model.accessors.size()) - 1;
    tinygltf::Mesh mesh;
    mesh.primitives.push_back(primitive);
    model.meshes.push_back(mesh);
    return static_cast<int>(model.meshes.size()) - 1;
}

MeshNodeInstance NodeAt(const int mesh, const glm::vec3& position, const glm::vec3& scale = glm::vec3(1.0F)) {
    return {0, mesh, glm::scale(glm::translate(glm::mat4(1.0F), position), scale)};
}

TEST(MeshBoundsTest, ReadsThePositionAccessorBounds) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {-1.0F, 0.0F, -2.0F}, {1.0F, 3.0F, 2.0F});

    const auto bounds = MeshBounds(model, mesh);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(-1.0F, 0.0F, -2.0F));
    EXPECT_EQ(bounds->max, glm::vec3(1.0F, 3.0F, 2.0F));
}

TEST(MeshBoundsTest, UnitesThePrimitivesOfAMesh) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    const int other = AddBoxMesh(model, {-5.0F, 2.0F, 0.5F}, {-4.0F, 6.0F, 0.7F});
    model.meshes[static_cast<std::size_t>(mesh)].primitives.push_back(model.meshes[static_cast<std::size_t>(other)].primitives[0]);

    const auto bounds = MeshBounds(model, mesh);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(-5.0F, 0.0F, 0.0F));
    EXPECT_EQ(bounds->max, glm::vec3(1.0F, 6.0F, 1.0F));
}

TEST(MeshBoundsTest, IsUnknownWithoutAccessorBounds) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    model.accessors[0].minValues.clear();

    EXPECT_FALSE(MeshBounds(model, mesh).has_value());
}

TEST(MeshBoundsTest, IsUnknownForQuantizedPositions) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    model.accessors[0].normalized = true;

    EXPECT_FALSE(MeshBounds(model, mesh).has_value());
}

TEST(MeshBoundsTest, IsUnknownForInvalidIndices) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    model.meshes[0].primitives[0].attributes["POSITION"] = 7;

    EXPECT_FALSE(MeshBounds(model, mesh).has_value());
    EXPECT_FALSE(MeshBounds(model, -1).has_value());
    EXPECT_FALSE(MeshBounds(model, 3).has_value());
}

TEST(PlanMeshDrawsTest, DrawsMeshesUsedOnceNodeByNode) {
    tinygltf::Model model;
    const int car = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));
    const int house = AddBoxMesh(model, glm::vec3(-5.0F), glm::vec3(5.0F));

    const auto plan = PlanMeshDraws(model, {NodeAt(car, {0.0F, 0.0F, 0.0F}), NodeAt(house, {50.0F, 0.0F, 0.0F})});

    EXPECT_EQ(plan.single_nodes, (std::vector<std::size_t> {0, 1}));
    EXPECT_TRUE(plan.instance_groups.empty());
}

TEST(PlanMeshDrawsTest, InstancesMeshesUsedByManyNodes) {
    tinygltf::Model model;
    const int tree = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));
    const int road = AddBoxMesh(model, glm::vec3(-100.0F), glm::vec3(100.0F));

    const auto plan =
        PlanMeshDraws(model, {NodeAt(tree, {0.0F, 0.0F, 0.0F}), NodeAt(road, {0.0F, 0.0F, 0.0F}), NodeAt(tree, {10.0F, 0.0F, 0.0F}), NodeAt(tree, {500.0F, 0.0F, 0.0F})});

    EXPECT_EQ(plan.single_nodes, (std::vector<std::size_t> {1}));
    ASSERT_EQ(plan.instance_groups.size(), 1U);
    const auto& group = plan.instance_groups[0];
    EXPECT_EQ(group.mesh, tree);
    EXPECT_FALSE(group.mirrored);
    EXPECT_EQ(group.buffer_offset, 0U);
    EXPECT_EQ(group.transforms.size(), 3U);
    ASSERT_EQ(group.clusters.size(), 2U) << "the tree 500 m away lies in another ground cell";
    EXPECT_EQ(group.clusters[0].instance_count + group.clusters[1].instance_count, 3U);
}

TEST(PlanMeshDrawsTest, RespectsTheMinimumInstanceCount) {
    tinygltf::Model model;
    const int tree = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));
    const std::vector<MeshNodeInstance> nodes {NodeAt(tree, {0.0F, 0.0F, 0.0F}), NodeAt(tree, {3.0F, 0.0F, 0.0F})};

    EXPECT_EQ(PlanMeshDraws(model, nodes, 3).instance_groups.size(), 0U);
    EXPECT_EQ(PlanMeshDraws(model, nodes, 2).instance_groups.size(), 1U);
}

// Mirrored transforms need the opposite front face winding, so they get a group of their own after the upright ones
// in the same instance buffer.
TEST(PlanMeshDrawsTest, SeparatesMirroredInstances) {
    tinygltf::Model model;
    const int sign = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));

    const auto plan = PlanMeshDraws(model, {NodeAt(sign, {0.0F, 0.0F, 0.0F}), NodeAt(sign, {2.0F, 0.0F, 0.0F}, {-1.0F, 1.0F, 1.0F}), NodeAt(sign, {4.0F, 0.0F, 0.0F})});

    ASSERT_EQ(plan.instance_groups.size(), 2U);
    EXPECT_FALSE(plan.instance_groups[0].mirrored);
    EXPECT_EQ(plan.instance_groups[0].transforms.size(), 2U);
    EXPECT_EQ(plan.instance_groups[0].buffer_offset, 0U);
    EXPECT_TRUE(plan.instance_groups[1].mirrored);
    EXPECT_EQ(plan.instance_groups[1].transforms.size(), 1U);
    EXPECT_EQ(plan.instance_groups[1].buffer_offset, 2U);
}

TEST(PlanMeshDrawsTest, DropsInvisibleDegenerateInstances) {
    tinygltf::Model model;
    const int tree = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));

    const auto plan = PlanMeshDraws(model, {NodeAt(tree, {0.0F, 0.0F, 0.0F}), NodeAt(tree, {2.0F, 0.0F, 0.0F}, glm::vec3(0.0F)), NodeAt(tree, {4.0F, 0.0F, 0.0F})});

    ASSERT_EQ(plan.instance_groups.size(), 1U);
    EXPECT_EQ(plan.instance_groups[0].transforms.size(), 2U);
}

TEST(PlanMeshDrawsTest, ComputesNodeAndModelBounds) {
    tinygltf::Model model;
    const int box = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));

    const auto plan = PlanMeshDraws(model, {NodeAt(box, {10.0F, 0.0F, 0.0F}), NodeAt(box, {0.0F, 0.0F, -20.0F}, glm::vec3(2.0F))});

    ASSERT_EQ(plan.node_bounds.size(), 2U);
    ASSERT_TRUE(plan.node_bounds[0].has_value());
    EXPECT_EQ(plan.node_bounds[0]->min, glm::vec3(9.0F, -1.0F, -1.0F));
    EXPECT_EQ(plan.node_bounds[1]->max, glm::vec3(2.0F, 2.0F, -18.0F));
    ASSERT_TRUE(plan.model_bounds.has_value());
    EXPECT_EQ(plan.model_bounds->min, glm::vec3(-2.0F, -2.0F, -22.0F));
    EXPECT_EQ(plan.model_bounds->max, glm::vec3(11.0F, 2.0F, 1.0F));
}

// A model whose extent is not fully known must never be culled as a whole; instances of a mesh without bounds form
// one cluster that is always drawn.
TEST(PlanMeshDrawsTest, UnknownMeshBoundsMakeTheModelUnbounded) {
    tinygltf::Model model;
    const int known = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));
    const int unknown = AddBoxMesh(model, glm::vec3(-1.0F), glm::vec3(1.0F));
    model.accessors[1].maxValues.clear();

    const auto plan = PlanMeshDraws(model, {NodeAt(known, {0.0F, 0.0F, 0.0F}), NodeAt(unknown, {0.0F, 0.0F, 0.0F}), NodeAt(unknown, {500.0F, 0.0F, 0.0F})});

    EXPECT_FALSE(plan.model_bounds.has_value());
    EXPECT_FALSE(plan.node_bounds[1].has_value());
    ASSERT_EQ(plan.instance_groups.size(), 1U);
    ASSERT_EQ(plan.instance_groups[0].clusters.size(), 1U);
    EXPECT_TRUE(std::isnan(plan.instance_groups[0].clusters[0].aabb_min.x));
}

TEST(PlanMeshDrawsTest, AModelWithoutNodesHasNothingToDraw) {
    const auto plan = PlanMeshDraws(tinygltf::Model(), {});

    EXPECT_TRUE(plan.single_nodes.empty());
    EXPECT_TRUE(plan.instance_groups.empty());
    EXPECT_FALSE(plan.model_bounds.has_value());
}

TEST(MeshDrawPlanTest, AnimatedAndSkinnedNodesAreNeverInstanced) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {-1.0F, -1.0F, -1.0F}, {1.0F, 1.0F, 1.0F});
    std::vector<MeshNodeInstance> nodes;
    nodes.reserve(4);
    for (int i = 0; i < 4; ++i) {
        nodes.push_back(NodeAt(mesh, {static_cast<float>(i) * 3.0F, 0.0F, 0.0F}));
    }
    nodes[0].animated = true;  // e.g. two wheels sharing the mesh of two static parts
    nodes[1].skinned = true;

    const MeshDrawPlan plan = PlanMeshDraws(model, nodes);

    EXPECT_EQ(plan.single_nodes, (std::vector<std::size_t> {0, 1}));
    ASSERT_EQ(plan.instance_groups.size(), 1U);
    EXPECT_EQ(plan.instance_groups[0].transforms.size(), 2U);
}

TEST(MeshDrawPlanTest, AnimatedNodesDoNotCountAsReferences) {
    tinygltf::Model model;
    const int mesh = AddBoxMesh(model, {-1.0F, -1.0F, -1.0F}, {1.0F, 1.0F, 1.0F});
    std::vector<MeshNodeInstance> nodes {NodeAt(mesh, {0.0F, 0.0F, 0.0F}), NodeAt(mesh, {3.0F, 0.0F, 0.0F})};
    nodes[1].animated = true;

    const MeshDrawPlan plan = PlanMeshDraws(model, nodes);

    EXPECT_EQ(plan.single_nodes, (std::vector<std::size_t> {0, 1}));
    EXPECT_TRUE(plan.instance_groups.empty());
}

}  // namespace
}  // namespace vecosim::render
