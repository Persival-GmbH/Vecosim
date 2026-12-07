// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/skin_rig.h"

#include <optional>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "assets/gltf_file_loader.h"
#include "support/human_skin_model.h"

namespace vecosim::assets {
namespace {

using test::AreMatricesEqual;

tinygltf::Model LoadSkinModel(const std::string& relative_path) {
    GltfLoadResult result = LoadGltfFile(test::AssetTestDataDirectory() / "skins" / relative_path);
    EXPECT_TRUE(result.model.has_value()) << result.error;
    return result.model ? std::move(*result.model) : tinygltf::Model {};
}

/// Pose given to every joint of the synthetic human that has one.
glm::mat4 TestPose(const std::string& /*joint*/) { return glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 2.0F, -1.0F)) * glm::rotate(glm::mat4(1.0F), 0.3F, {1, 2, 3}); }

std::vector<std::optional<glm::mat4>> PosesExcept(const std::vector<std::string>& bones_to_exclude) {
    // Joints below an excluded joint get no pose either.
    const auto expected_rest = test::ExpectedRestJointMatrices();
    std::vector<std::optional<glm::mat4>> poses(test::HumanBones().size());
    std::vector<std::pair<int, bool>> stack {{0, false}};
    while (!stack.empty()) {
        const auto [index, parent_excluded] = stack.back();
        stack.pop_back();
        const auto& bone = test::HumanBones()[static_cast<std::size_t>(index)];
        const bool excluded = parent_excluded || std::find(bones_to_exclude.begin(), bones_to_exclude.end(), bone.name) != bones_to_exclude.end();
        if (!excluded) {
            poses[static_cast<std::size_t>(index)] = TestPose(bone.name);
        }
        for (const int child : bone.children) {
            stack.emplace_back(child, excluded);
        }
    }
    return poses;
}

TEST(SkinRigTest, LoadsJointAndInverseBindMatricesOfSimpleSkin) {
    const auto model = LoadSkinModel("simple_skin/SimpleSkin.gltf");
    const auto rigs = LoadSkinRigs(model);

    ASSERT_EQ(rigs.size(), 1U);
    ASSERT_EQ(rigs[0].joints.size(), 2U);
    EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[0], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[0], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[1], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[1], glm::mat4(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1)));
    ASSERT_EQ(rigs[0].joint_children[0].size(), 1U);
    EXPECT_EQ(rigs[0].joint_children[0][0], 1);
}

TEST(SkinRigTest, LoadsJointAndInverseBindMatricesOfWorm) {
    const auto model = LoadSkinModel("worm/Worm.gltf");
    const auto rigs = LoadSkinRigs(model);

    ASSERT_EQ(rigs.size(), 1U);
    ASSERT_EQ(rigs[0].joints.size(), 3U);
    EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[0], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[0], glm::mat4(0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[1], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[1], glm::mat4(0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, -0.639918, 0, 1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[2], glm::mat4(1)));
    EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[2], glm::mat4(0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, -1.306584, 0, 1)));
}

TEST(SkinRigTest, LoadsASkinWhoseArmatureIsNotARoot) {
    const auto model = LoadSkinModel("not_root_skin/not_root_skin.gltf");
    const auto rigs = LoadSkinRigs(model);

    // The values are from Blender; do not change them.
    const std::vector<glm::mat4> expected_inverse_bind_matrices = {glm::mat4(0.345162, 0.609789, -0.061523, -0.000000, -0.499612, 0.320846, 0.377109, 0.000000, 0.354987, -0.141352,
                                                                             0.590566, -0.000000, -0.000000, 0.000000, -0.000000, 1.000000),
                                                                   glm::mat4(0.275999, 0.569527, 0.306967, -0.000000, -0.518117, -0.005312, 0.475701, 0.000000, 0.387485, -0.412766,
                                                                             0.417426, -0.000000, 0.106528, -0.816412, -0.567559, 1.000000),
                                                                   glm::mat4(0.351406, 0.526955, 0.305936, -0.000000, -0.497606, 0.044355, 0.495162, 0.000000, 0.351664, -0.463805,
                                                                             0.394946, -0.000000, -0.009945, -0.810734, -0.585330, 1.000000),
                                                                   glm::mat4(0.086212, 0.689868, -0.106839, -0.000000, -0.536553, 0.134349, 0.434541, 0.000000, 0.446591, 0.028238,
                                                                             0.542700, -0.000000, 0.732931, -1.627970, 0.570959, 1.000000),
                                                                   glm::mat4(0.339566, 0.021631, 0.615623, -0.000000, -0.544827, -0.317473, 0.311672, 0.000000, 0.287442, -0.627302,
                                                                             -0.136506, -0.000000, -0.110218, 0.107774, -2.444088, 1.000000)};
    ASSERT_EQ(rigs.size(), 1U);
    ASSERT_EQ(rigs[0].joints.size(), expected_inverse_bind_matrices.size());
    for (std::size_t i = 0; i < expected_inverse_bind_matrices.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[i], glm::mat4(1.0F))) << "joint " << i;
        EXPECT_TRUE(AreMatricesEqual(rigs[0].inverse_bind_matrices[i], expected_inverse_bind_matrices[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, RestPoseOfTheHumanModel) {
    const auto human = test::CreateOpenMaterialHumanModel();
    const auto rigs = LoadSkinRigs(human);

    ASSERT_EQ(rigs.size(), 1U);
    ASSERT_EQ(rigs[0].rest_joint_matrices.size(), 20U);
    ASSERT_EQ(rigs[0].inverse_bind_matrices.size(), 20U);
    EXPECT_EQ(rigs[0].joint_names[5], "Upper_Spine");
    const auto expected = test::ExpectedRestJointMatrices();
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(rigs[0].rest_joint_matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, PosedJointsUseTheirPoseAndTheOthersFollowTheirParents) {
    const auto human = test::CreateOpenMaterialHumanModel();
    const auto rigs = LoadSkinRigs(human);
    const std::vector<std::string> bones_to_exclude = {"Shoulder_Left", "Shoulder_Right"};

    const auto matrices = PoseJointMatrices(rigs.at(0), human, PosesExcept(bones_to_exclude));

    const auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, TestPose);
    ASSERT_EQ(matrices.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, PartialPosesKeepTheRestOfTheSkeletonAttached) {
    const auto human = test::CreateOpenMaterialHumanModel();
    const auto rigs = LoadSkinRigs(human);
    const std::vector<std::string> posed = {"Root", "Hip", "Lower_Spine"};
    std::vector<std::string> bones_to_exclude;
    for (const auto& bone : test::HumanBones()) {
        if (std::find(posed.begin(), posed.end(), bone.name) == posed.end()) {
            bones_to_exclude.push_back(bone.name);
        }
    }

    const auto matrices = PoseJointMatrices(rigs.at(0), human, PosesExcept(bones_to_exclude));

    const auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, TestPose);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, NoPosesGiveTheRestPose) {
    const auto human = test::CreateOpenMaterialHumanModel();
    const auto rigs = LoadSkinRigs(human);

    const auto matrices = PoseJointMatrices(rigs.at(0), human, {});

    // The root keeps its rest pose, and all others follow it with their local transforms: the rest pose again.
    const auto expected = test::ExpectedRestJointMatrices();
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, NonJointChildrenAreNotTreatedAsJoints) {
    auto human = test::CreateOpenMaterialHumanModel();
    tinygltf::Node mesh_node;  // a child of the head that is not a joint
    mesh_node.name = "Hair";
    human.nodes.push_back(mesh_node);
    human.nodes[static_cast<std::size_t>(test::HumanBoneIndex("Head"))].children.push_back(static_cast<int>(human.nodes.size() - 1));
    const auto rigs = LoadSkinRigs(human);

    EXPECT_TRUE(rigs.at(0).joint_children.at(static_cast<std::size_t>(test::HumanBoneIndex("Head"))).empty());
    const auto matrices = PoseJointMatrices(rigs.at(0), human, PosesExcept({"Neck"}));
    const auto expected = test::ExpectedPosedJointMatrices({"Neck"}, TestPose);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(SkinRigTest, SkinWithoutInverseBindMatricesUsesIdentities) {
    auto human = test::CreateOpenMaterialHumanModel();
    human.skins[0].inverseBindMatrices = -1;
    std::vector<std::string> warnings;

    const auto rigs = LoadSkinRigs(human, &warnings);

    EXPECT_TRUE(warnings.empty());
    EXPECT_TRUE(AreMatricesEqual(rigs.at(0).inverse_bind_matrices.at(3), glm::mat4(1.0F)));
}

TEST(SkinRigTest, InvalidInverseBindMatricesAreReplacedAndReported) {
    auto human = test::CreateOpenMaterialHumanModel();
    human.accessors[0].count = 3;  // fewer matrices than joints
    std::vector<std::string> warnings;

    const auto rigs = LoadSkinRigs(human, &warnings);

    ASSERT_EQ(warnings.size(), 1U);
    ASSERT_EQ(rigs.at(0).inverse_bind_matrices.size(), 20U);
    EXPECT_TRUE(AreMatricesEqual(rigs.at(0).inverse_bind_matrices.at(0), glm::mat4(1.0F)));
}

TEST(SkinRigTest, ModelWithoutSkinsHasNoRigs) { EXPECT_TRUE(LoadSkinRigs(tinygltf::Model {}).empty()); }

}  // namespace
}  // namespace vecosim::assets
