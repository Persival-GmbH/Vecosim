// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/node_transforms.h"

#include <cstddef>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-5F;

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

glm::vec3 TransformPoint(const glm::mat4& matrix, const glm::vec3& point) { return {matrix * glm::vec4(point, 1.0F)}; }

tinygltf::Node MeshNode(const int mesh) {
    tinygltf::Node node;
    node.mesh = mesh;
    return node;
}

/// Model with one scene: root (translated) -> child (mesh 0); a second root with mesh 1.
tinygltf::Model MakeHierarchy() {
    tinygltf::Model model;
    model.meshes.resize(2);
    tinygltf::Node root;
    root.translation = {1.0, 2.0, 3.0};
    root.children = {1};
    tinygltf::Node child = MeshNode(0);
    child.scale = {2.0, 2.0, 2.0};
    model.nodes = {root, child, MeshNode(1)};
    tinygltf::Scene scene;
    scene.nodes = {0, 2};
    model.scenes.push_back(scene);
    return model;
}

TEST(RenderNodeTransformsTest, EmptyNodeIsIdentity) { EXPECT_EQ(NodeLocalMatrix(tinygltf::Node()), glm::mat4(1.0F)); }

TEST(RenderNodeTransformsTest, MatrixIsReadColumnMajor) {
    tinygltf::Node node;
    node.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1};

    ExpectNear(TransformPoint(NodeLocalMatrix(node), {0.0F, 0.0F, 0.0F}), {5.0F, 6.0F, 7.0F});
}

TEST(RenderNodeTransformsTest, TranslationRotationScaleAreAppliedAsTRS) {
    tinygltf::Node node;
    node.translation = {10.0, 0.0, 0.0};
    node.rotation = {0.0, 0.0, 0.7071068, 0.7071068};  // x, y, z, w: +90 degrees about z
    node.scale = {2.0, 1.0, 1.0};

    // (1, 0, 0) -> scaled (2, 0, 0) -> rotated (0, 2, 0) -> translated (10, 2, 0)
    ExpectNear(TransformPoint(NodeLocalMatrix(node), {1.0F, 0.0F, 0.0F}), {10.0F, 2.0F, 0.0F});
}

TEST(RenderNodeTransformsTest, MalformedVectorsAreIgnored) {
    tinygltf::Node node;
    node.translation = {1.0, 2.0};
    node.matrix = {1.0, 2.0, 3.0};

    EXPECT_EQ(NodeLocalMatrix(node), glm::mat4(1.0F));
}

TEST(RenderNodeTransformsTest, SceneToDrawPrefersTheDefaultScene) {
    tinygltf::Model model;
    EXPECT_EQ(SceneToDraw(model), -1);
    model.scenes.resize(3);
    EXPECT_EQ(SceneToDraw(model), 0);
    model.defaultScene = 2;
    EXPECT_EQ(SceneToDraw(model), 2);
    model.defaultScene = 7;
    EXPECT_EQ(SceneToDraw(model), 0);
}

TEST(RenderNodeTransformsTest, MeshNodesAccumulateParentTransforms) {
    const auto instances = CollectMeshNodes(MakeHierarchy());

    ASSERT_EQ(instances.size(), 2U);
    EXPECT_EQ(instances[0].node, 1);
    EXPECT_EQ(instances[0].mesh, 0);
    ExpectNear(TransformPoint(instances[0].model_from_node, {1.0F, 1.0F, 1.0F}), {3.0F, 4.0F, 5.0F});
    EXPECT_EQ(instances[1].node, 2);
    EXPECT_EQ(instances[1].mesh, 1);
    EXPECT_EQ(instances[1].model_from_node, glm::mat4(1.0F));
}

TEST(RenderNodeTransformsTest, NodesOutsideTheDrawnSceneAreSkipped) {
    tinygltf::Model model = MakeHierarchy();
    tinygltf::Scene other;
    other.nodes = {2};
    model.scenes.push_back(other);
    model.defaultScene = 1;

    const auto instances = CollectMeshNodes(model);

    ASSERT_EQ(instances.size(), 1U);
    EXPECT_EQ(instances[0].mesh, 1);
}

TEST(RenderNodeTransformsTest, InvalidIndicesAndCyclesAreSkipped) {
    tinygltf::Model model;
    model.meshes.resize(1);
    tinygltf::Node first = MeshNode(0);
    first.children = {1, 42};
    tinygltf::Node second = MeshNode(5);  // invalid mesh
    second.children = {0};                // cycle
    model.nodes = {first, second};
    tinygltf::Scene scene;
    scene.nodes = {0, -1};
    model.scenes.push_back(scene);

    const auto instances = CollectMeshNodes(model);

    ASSERT_EQ(instances.size(), 1U);
    EXPECT_EQ(instances[0].node, 0);
}

TEST(RenderNodeTransformsTest, ModelWithoutSceneHasNoMeshNodes) {
    tinygltf::Model model;
    model.meshes.resize(1);
    model.nodes = {MeshNode(0)};

    EXPECT_TRUE(CollectMeshNodes(model).empty());
}

TEST(RenderNodeTransformsTest, VeryDeepHierarchiesAreCutOff) {
    constexpr int kDepth = 1000;
    tinygltf::Model model;
    model.meshes.resize(1);
    for (int i = 0; i < kDepth; ++i) {
        tinygltf::Node node = MeshNode(0);
        if (i + 1 < kDepth) {
            node.children = {i + 1};
        }
        model.nodes.push_back(node);
    }
    tinygltf::Scene scene;
    scene.nodes = {0};
    model.scenes.push_back(scene);

    const auto instances = CollectMeshNodes(model);

    EXPECT_GT(instances.size(), 200U);
    EXPECT_LT(instances.size(), static_cast<std::size_t>(kDepth));
}

/// A vehicle-like hierarchy: root (translated) -> wheel group (translated) -> steering group -> wheel mesh, plus a body mesh.
tinygltf::Model MakeWheelHierarchy() {
    tinygltf::Model model;
    model.meshes.resize(2);
    tinygltf::Node root;
    root.translation = {0.0, 1.0, 0.0};
    root.children = {1, 4};
    tinygltf::Node wheel_group;
    wheel_group.name = "Grp_Wheel_0_0";
    wheel_group.translation = {2.0, 0.0, 0.0};
    wheel_group.children = {2};
    tinygltf::Node steering;
    steering.name = "Grp_Wheel_Steering_Rotating_0_0";
    steering.children = {3};
    tinygltf::Node wheel = MeshNode(0);
    wheel.translation = {0.0, 0.0, 0.5};
    model.nodes = {root, wheel_group, steering, wheel, MeshNode(1)};
    tinygltf::Scene scene;
    scene.nodes = {0};
    model.scenes.push_back(scene);
    return model;
}

TEST(RenderNodeTransformsTest, MeshNodesBelowAnimatableNodesAreAnimatedWithTheirPath) {
    const auto model = MakeWheelHierarchy();
    std::vector<bool> animatable(model.nodes.size(), false);
    animatable[1] = true;

    const auto instances = CollectMeshNodes(model, animatable);

    ASSERT_EQ(instances.size(), 2U);
    EXPECT_EQ(instances[0].node, 3);
    EXPECT_TRUE(instances[0].animated);
    EXPECT_EQ(instances[0].path, (std::vector<int> {0, 1, 2, 3}));
    EXPECT_EQ(instances[1].node, 4);
    EXPECT_FALSE(instances[1].animated);
    EXPECT_TRUE(instances[1].path.empty());
}

TEST(RenderNodeTransformsTest, AnimatableMeshNodeIsAnimatedItself) {
    const auto model = MakeWheelHierarchy();
    std::vector<bool> animatable(model.nodes.size(), false);
    animatable[4] = true;

    const auto instances = CollectMeshNodes(model, animatable);

    EXPECT_FALSE(instances.at(0).animated);
    EXPECT_TRUE(instances.at(1).animated);
    EXPECT_EQ(instances.at(1).path, (std::vector<int> {0, 4}));
}

TEST(RenderNodeTransformsTest, SkinnedMeshNodesAreMarked) {
    auto model = MakeWheelHierarchy();
    model.nodes[4].skin = 0;

    const auto instances = CollectMeshNodes(model);

    EXPECT_FALSE(instances.at(0).skinned);
    EXPECT_TRUE(instances.at(1).skinned);
}

TEST(RenderNodeTransformsTest, PoseWithoutOverridesMatchesTheFile) {
    const auto model = MakeWheelHierarchy();
    const std::vector<bool> animatable(model.nodes.size(), true);
    const auto instances = CollectMeshNodes(model, animatable);

    for (const auto& instance : instances) {
        EXPECT_EQ(PosedModelFromNode(model, instance.path, {}), instance.model_from_node);
    }
}

TEST(RenderNodeTransformsTest, MultiplyingOverrideAppliesAfterTheNodeAndMovesItsChildren) {
    const auto model = MakeWheelHierarchy();
    const glm::mat4 turn = glm::rotate(glm::mat4(1.0F), glm::radians(90.0F), glm::vec3(0.0F, 1.0F, 0.0F));

    const glm::mat4 posed = PosedModelFromNode(model, {0, 1, 2, 3}, {NodeOverride {2, NodeOverrideMode::kMultiply, turn}});

    // The wheel offset (0, 0, 0.5) is turned about y to (0.5, 0, 0), then the groups place it at (2, 1, 0).
    ExpectNear(TransformPoint(posed, {0.0F, 0.0F, 0.0F}), {2.5F, 1.0F, 0.0F});
}

TEST(RenderNodeTransformsTest, ReplacingOverrideIgnoresTheParents) {
    const auto model = MakeWheelHierarchy();
    const glm::mat4 place = glm::translate(glm::mat4(1.0F), glm::vec3(7.0F, 8.0F, 9.0F));

    const glm::mat4 posed = PosedModelFromNode(model, {0, 1, 2, 3}, {NodeOverride {1, NodeOverrideMode::kReplace, place}});

    ExpectNear(TransformPoint(posed, {0.0F, 0.0F, 0.0F}), {7.0F, 8.0F, 9.5F});
}

TEST(RenderNodeTransformsTest, OverridesOfOtherNodesAndInvalidPathEntriesAreIgnored) {
    const auto model = MakeWheelHierarchy();
    const glm::mat4 place = glm::translate(glm::mat4(1.0F), glm::vec3(7.0F, 8.0F, 9.0F));

    const glm::mat4 posed = PosedModelFromNode(model, {0, 99, 4}, {NodeOverride {1, NodeOverrideMode::kReplace, place}});

    ExpectNear(TransformPoint(posed, {0.0F, 0.0F, 0.0F}), {0.0F, 1.0F, 0.0F});
}

TEST(RenderNodeTransformsTest, SkinJointOffsetsArePrefixSums) {
    tinygltf::Model model;
    EXPECT_EQ(SkinJointOffsets(model), (std::vector<std::size_t> {0}));
    model.skins.resize(3);
    model.skins[0].joints = {0, 1, 2};
    model.skins[2].joints = {3, 4};

    EXPECT_EQ(SkinJointOffsets(model), (std::vector<std::size_t> {0, 3, 3, 5}));
}

}  // namespace
}  // namespace vecosim::render
