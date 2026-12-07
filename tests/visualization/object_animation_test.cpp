// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/object_animation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "assets/skin_rig.h"
#include "render/model/node_transforms.h"
#include "support/human_skin_model.h"
#include "visualization/scene_composer.h"

namespace vecosim::visualization {
namespace {

using Bone = osi3::MovingObject::PedestrianAttributes::Bone;
using test::AreMatricesEqual;

// The y-up OpenGL world of the previous implementation, used here as an independent reference: positions were mapped
// with (x, y, z) -> (x, z, -y), rotations with T * R * T^-1, and glTF models were used in it without conversion.
namespace reference {

glm::vec3 MoveToOpenGlCoord(const glm::vec3& osi) { return {osi.x, osi.z, -osi.y}; }

glm::mat3 GetRotationMatrix(const double yaw, const double pitch, const double roll) {
    return {static_cast<float>(cos(pitch) * cos(yaw)),
            static_cast<float>(cos(pitch) * sin(yaw)),
            static_cast<float>(-sin(pitch)),
            static_cast<float>(sin(roll) * sin(pitch) * cos(yaw) - cos(roll) * sin(yaw)),
            static_cast<float>(sin(roll) * sin(pitch) * sin(yaw) + cos(roll) * cos(yaw)),
            static_cast<float>(sin(roll) * cos(pitch)),
            static_cast<float>(cos(roll) * sin(pitch) * cos(yaw) + sin(roll) * sin(yaw)),
            static_cast<float>(cos(roll) * sin(pitch) * sin(yaw) - sin(roll) * cos(yaw)),
            static_cast<float>(cos(roll) * cos(pitch))};
}

glm::mat3 GetRotationMatrixInOpenglCoordinates(const double yaw, const double pitch, const double roll) {
    return {static_cast<float>(cos(pitch) * cos(yaw)),
            static_cast<float>(-sin(pitch)),
            static_cast<float>(-cos(pitch) * sin(yaw)),
            static_cast<float>(cos(roll) * sin(pitch) * cos(yaw) + sin(roll) * sin(yaw)),
            static_cast<float>(cos(roll) * cos(pitch)),
            static_cast<float>(sin(roll) * cos(yaw) - cos(roll) * sin(pitch) * sin(yaw)),
            static_cast<float>(cos(roll) * sin(yaw) - sin(roll) * sin(pitch) * cos(yaw)),
            static_cast<float>(-sin(roll) * cos(pitch)),
            static_cast<float>(sin(roll) * sin(pitch) * sin(yaw) + cos(roll) * cos(yaw))};
}

glm::mat3 GetRotationMatrixInOpenglCoordinates(const osi3::Orientation3d& orientation) {
    return GetRotationMatrixInOpenglCoordinates(orientation.yaw(), orientation.pitch(), orientation.roll());
}

/// Maps the y-up OpenGL world back to the OSI world: T^-1.
const glm::mat4 kOpenGlToOsi {glm::vec4(1, 0, 0, 0), glm::vec4(0, 0, 1, 0), glm::vec4(0, -1, 0, 0), glm::vec4(0, 0, 0, 1)};

/// Global matrix of an object model with its origin on the ground.
glm::mat4 GlobalModelMatrix(const glm::vec3& position, const osi3::Orientation3d& orientation, const float height) {
    const glm::vec3 rotated_z = GetRotationMatrix(orientation.yaw(), orientation.pitch(), orientation.roll())[2];
    const glm::vec3 origin = position - (height / 2.0F) * rotated_z;
    return glm::translate(glm::mat4(1.0F), MoveToOpenGlCoord(origin)) * glm::mat4(GetRotationMatrixInOpenglCoordinates(orientation));
}

/// Transform of a mesh node below wheel groups: the walk over its ancestors with the wheel rules.
glm::mat4 WheelMeshMatrix(const tinygltf::Model& model, const std::vector<int>& path, const glm::vec3& position, const osi3::Orientation3d& orientation, const float height,
                          const osi3::MovingObject::VehicleAttributes::WheelData& wheel) {
    glm::mat4 root_matrix = GlobalModelMatrix(position, orientation, height);
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const auto& node = model.nodes[static_cast<std::size_t>(path[i])];
        root_matrix = root_matrix * render::NodeLocalMatrix(node);
        if (node.name.find("Steering_Rotating") != std::string::npos) {
            root_matrix = root_matrix * glm::mat4(GetRotationMatrixInOpenglCoordinates(wheel.orientation()));
        } else if (node.name.find("Steering") != std::string::npos) {
            osi3::Orientation3d no_pitch = wheel.orientation();
            no_pitch.set_pitch(0);
            root_matrix = root_matrix * glm::mat4(GetRotationMatrixInOpenglCoordinates(no_pitch));
        } else if (node.name.find("Grp_Wheel") != std::string::npos) {
            const glm::vec3 wheel_position(wheel.position().x(), wheel.position().y(), wheel.position().z());
            const glm::vec3 transformed = GetRotationMatrix(orientation.yaw(), orientation.pitch(), orientation.roll()) * wheel_position + position;
            root_matrix = glm::translate(glm::mat4(1.0F), MoveToOpenGlCoord(transformed)) * glm::mat4(GetRotationMatrixInOpenglCoordinates(orientation));
        }
    }
    return root_matrix * render::NodeLocalMatrix(model.nodes[static_cast<std::size_t>(path.back())]);
}

/// Pose of a joint from an OSI bone.
glm::mat4 GetTransformationMatrix(const Bone& bone) {
    const glm::mat3 final_rotation = GetRotationMatrixInOpenglCoordinates(bone.orientation());
    const glm::mat3 result {final_rotation[0][0],  final_rotation[0][1], final_rotation[0][2], -final_rotation[2][0], -final_rotation[2][1],
                            -final_rotation[2][2], final_rotation[1][0], final_rotation[1][1], final_rotation[1][2]};
    const glm::vec3 position(bone.position().x(), bone.position().y(), bone.position().z());
    return glm::translate(glm::mat4(1.0F), MoveToOpenGlCoord(position)) * glm::mat4(result);
}

}  // namespace reference

/// A vehicle model: Grp_Root -> Grp_Exterior (offset) -> wheel group -> steering groups -> wheel meshes, and a body.
tinygltf::Model MakeVehicleModel() {
    tinygltf::Model model;
    model.meshes.resize(3);
    const auto add = [&model](const std::string& name, const std::vector<int>& children, const int mesh = -1) {
        tinygltf::Node node;
        node.name = name;
        node.children = children;
        node.mesh = mesh;
        model.nodes.push_back(node);
    };
    add("Grp_Root", {1, 7});                      // 0
    add("Grp_Exterior", {2});                     // 1
    add("Grp_Wheel_0_0", {3, 5});                 // 2
    add("Grp_Wheel_Steering_0_0", {4});           // 3
    add("Brake_Caliper", {}, 0);                  // 4
    add("Grp_Wheel_Steering_Rotating_0_0", {6});  // 5
    add("Wheel_FR", {}, 1);                       // 6
    add("Body", {}, 2);                           // 7
    model.nodes[1].translation = {0.1, 0.05, 0.0};
    model.nodes[2].translation = {1.2544, 0.3304, 0.659};
    model.nodes[6].translation = {0.0, 0.0, 0.02};
    tinygltf::Scene scene;
    scene.nodes = {0};
    model.scenes.push_back(scene);
    return model;
}

osi3::MovingObject MakeVehicle(const glm::vec3& wheel_position) {
    osi3::MovingObject object;
    auto* base = object.mutable_base();
    base->mutable_position()->set_x(10.0);
    base->mutable_position()->set_y(-3.0);
    base->mutable_position()->set_z(0.8);
    base->mutable_orientation()->set_yaw(0.7);
    base->mutable_orientation()->set_pitch(0.05);
    base->mutable_orientation()->set_roll(-0.02);
    base->mutable_dimension()->set_height(1.6);
    auto* wheel = object.mutable_vehicle_attributes()->add_wheel_data();
    wheel->set_axle(0);
    wheel->set_index(0);
    wheel->mutable_position()->set_x(wheel_position.x);
    wheel->mutable_position()->set_y(wheel_position.y);
    wheel->mutable_position()->set_z(wheel_position.z);
    wheel->mutable_orientation()->set_yaw(0.3);
    wheel->mutable_orientation()->set_pitch(2.1);
    wheel->mutable_orientation()->set_roll(0.01);
    return object;
}

/// World transform of a mesh node of the vehicle as Vecosim draws it.
glm::mat4 VecosimWorldMatrix(const tinygltf::Model& model, const osi3::MovingObject& object, const std::vector<int>& path) {
    const auto& base = object.base();
    const glm::vec3 position(base.position().x(), base.position().y(), base.position().z());
    const glm::vec3 orientation(base.orientation().roll(), base.orientation().pitch(), base.orientation().yaw());
    const auto height = static_cast<float>(base.dimension().height());
    const glm::mat4 model_matrix = ObjectModelMatrix(position, orientation, height, assets::ModelOrigin::kGroundCenter);
    const auto overrides = WheelNodeOverrides(assets::FindWheelNodes(model), object.vehicle_attributes(), ModelOriginOffset(height, assets::ModelOrigin::kGroundCenter));
    return model_matrix * render::PosedModelFromNode(model, path, overrides);
}

glm::mat4 ReferenceWorldMatrix(const tinygltf::Model& model, const osi3::MovingObject& object, const std::vector<int>& path) {
    const auto& base = object.base();
    const glm::vec3 position(base.position().x(), base.position().y(), base.position().z());
    return reference::kOpenGlToOsi *
           reference::WheelMeshMatrix(model, path, position, base.orientation(), static_cast<float>(base.dimension().height()), object.vehicle_attributes().wheel_data(0));
}

bool AreMatricesNear(const glm::mat4& first, const glm::mat4& second) {
    constexpr float kEpsilon = 1e-4F;
    for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
            if (std::fabs(first[column][row] - second[column][row]) > kEpsilon) {
                return false;
            }
        }
    }
    return true;
}

TEST(ObjectAnimationTest, SteeredWheelPartsMatchTheReference) {
    const auto model = MakeVehicleModel();
    const auto object = MakeVehicle({1.25F, -0.7F, -0.47F});

    EXPECT_TRUE(AreMatricesNear(VecosimWorldMatrix(model, object, {0, 1, 2, 3, 4}), ReferenceWorldMatrix(model, object, {0, 1, 2, 3, 4})));
}

TEST(ObjectAnimationTest, SteeredAndSpinningWheelMatchesTheReference) {
    const auto model = MakeVehicleModel();
    const auto object = MakeVehicle({1.25F, -0.7F, -0.47F});

    EXPECT_TRUE(AreMatricesNear(VecosimWorldMatrix(model, object, {0, 1, 2, 5, 6}), ReferenceWorldMatrix(model, object, {0, 1, 2, 5, 6})));
}

TEST(ObjectAnimationTest, WheelCenterLiesAtTheOsiWheelPosition) {
    const auto model = MakeVehicleModel();
    const auto object = MakeVehicle({1.25F, -0.7F, -0.47F});

    const glm::mat4 world = VecosimWorldMatrix(model, object, {0, 1, 2, 5});

    const auto& base = object.base();
    const glm::mat4 pose = PoseMatrix(glm::vec3(10.0F, -3.0F, 0.8F), glm::vec3(base.orientation().roll(), base.orientation().pitch(), base.orientation().yaw()));
    const glm::vec3 expected = glm::vec3(pose * glm::vec4(1.25F, -0.7F, -0.47F, 1.0F));
    const glm::vec3 center = glm::vec3(world * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
    EXPECT_NEAR(center.x, expected.x, 1e-4F);
    EXPECT_NEAR(center.y, expected.y, 1e-4F);
    EXPECT_NEAR(center.z, expected.z, 1e-4F);
}

TEST(ObjectAnimationTest, WheelPositionWithZeroComponentsIsApplied) {
    // Previously a wheel was only placed if all three coordinates were non-zero; now any given position counts.
    const auto model = MakeVehicleModel();
    const auto object = MakeVehicle({1.25F, -0.7F, 0.0F});

    const auto overrides = WheelNodeOverrides(assets::FindWheelNodes(model), object.vehicle_attributes(), glm::vec3(0.0F, 0.0F, -0.8F));

    const auto wheel = std::find_if(overrides.begin(), overrides.end(), [](const render::NodeOverride& entry) { return entry.node == 2; });
    ASSERT_NE(wheel, overrides.end());
    EXPECT_EQ(wheel->mode, render::NodeOverrideMode::kReplace);
    EXPECT_TRUE(AreMatricesNear(VecosimWorldMatrix(model, object, {0, 1, 2, 5, 6}), ReferenceWorldMatrix(model, object, {0, 1, 2, 5, 6})));
}

TEST(ObjectAnimationTest, WheelWithoutPositionKeepsItsPlaceButTurns) {
    const auto model = MakeVehicleModel();
    auto object = MakeVehicle({1.25F, -0.7F, -0.47F});
    object.mutable_vehicle_attributes()->mutable_wheel_data(0)->clear_position();

    const auto overrides = WheelNodeOverrides(assets::FindWheelNodes(model), object.vehicle_attributes(), glm::vec3(0.0F));

    ASSERT_EQ(overrides.size(), 2U);
    EXPECT_EQ(overrides[0].node, 3);
    EXPECT_EQ(overrides[1].node, 5);
}

TEST(ObjectAnimationTest, WheelsWithoutDataKeepTheirModelTransform) {
    const auto model = MakeVehicleModel();
    auto object = MakeVehicle({1.25F, -0.7F, -0.47F});
    object.mutable_vehicle_attributes()->mutable_wheel_data(0)->set_axle(1);  // data for another wheel only

    EXPECT_TRUE(WheelNodeOverrides(assets::FindWheelNodes(model), object.vehicle_attributes(), glm::vec3(0.0F)).empty());
}

TEST(ObjectAnimationTest, SteeringTurnsWithoutSpinAndRotatingPartsSpin) {
    const auto model = MakeVehicleModel();
    auto object = MakeVehicle({1.25F, -0.7F, -0.47F});
    object.mutable_vehicle_attributes()->mutable_wheel_data(0)->mutable_orientation()->set_roll(0.0);  // no camber

    const auto overrides = WheelNodeOverrides(assets::FindWheelNodes(model), object.vehicle_attributes(), glm::vec3(0.0F));

    ASSERT_EQ(overrides.size(), 3U);
    // The axle is the glTF z axis (the OSI y axis): the spin (pitch) turns about it, the steering alone does not.
    const glm::vec3 axle(0.0F, 0.0F, 1.0F);
    const glm::vec3 steered_axle = glm::vec3(overrides[1].matrix * glm::vec4(axle, 0.0F));
    const glm::vec3 spun_axle = glm::vec3(overrides[2].matrix * glm::vec4(axle, 0.0F));
    EXPECT_NEAR(glm::length(steered_axle - spun_axle), 0.0F, 1e-5F);
    const glm::vec3 forward(1.0F, 0.0F, 0.0F);
    EXPECT_NEAR(glm::vec3(overrides[1].matrix * glm::vec4(forward, 0.0F)).y, 0.0F, 1e-5F);  // without the pitch it stays level
    EXPECT_GT(std::fabs(glm::vec3(overrides[2].matrix * glm::vec4(forward, 0.0F)).y), 0.5F);
}

TEST(ObjectAnimationTest, ModelOriginOffsetLowersGroundModelsByHalfTheHeight) {
    EXPECT_EQ(ModelOriginOffset(1.6F, assets::ModelOrigin::kGroundCenter), glm::vec3(0.0F, 0.0F, -0.8F));
    EXPECT_EQ(ModelOriginOffset(1.6F, assets::ModelOrigin::kBoundingBoxCenter), glm::vec3(0.0F));
}

// Name of the OSI enum value that a joint name stands for, e.g. "Upper_Arm_Left" -> "TYPE_UPPER_ARM_L".
std::string EnumNameOfJoint(std::string name) {
    for (const auto& [side, letter] : {std::pair<std::string, std::string> {"_Left", "_L"}, {"_Right", "_R"}}) {
        if (name.size() > side.size() && name.compare(name.size() - side.size(), side.size(), side) == 0) {
            name.resize(name.size() - side.size());
            name += letter;
        }
    }
    std::transform(name.begin(), name.end(), name.begin(), [](const unsigned char character) { return static_cast<char>(std::toupper(character)); });
    return "TYPE_" + name;
}

TEST(ObjectAnimationTest, JointNamesMapToTheOsiBoneTypes) {
    for (const auto& bone : test::HumanBones()) {
        const auto type = BoneTypeOfJoint(bone.name);
        ASSERT_TRUE(type.has_value()) << bone.name;
        EXPECT_EQ(Bone::Type_Name(*type), EnumNameOfJoint(bone.name));
    }
    EXPECT_EQ(test::HumanBones().size(), 20U);
    EXPECT_FALSE(BoneTypeOfJoint("Hand_Left").has_value());
    EXPECT_FALSE(BoneTypeOfJoint("Eye_Left").has_value());
}

/// Human model data with its skin.
assets::ModelData HumanModelData() {
    assets::ModelData model;
    model.gltf = test::CreateOpenMaterialHumanModel();
    model.skins = assets::LoadSkinRigs(model.gltf);
    return model;
}

/// OSI bones for all joints except the excluded ones and those below them, all with the same pose.
osi3::MovingObject::PedestrianAttributes MakeBones(const std::vector<std::string>& bones_to_exclude) {
    osi3::MovingObject::PedestrianAttributes pedestrian;
    std::vector<int> stack {0};
    while (!stack.empty()) {
        const int index = stack.back();
        stack.pop_back();
        const auto& joint = test::HumanBones()[static_cast<std::size_t>(index)];
        if (std::find(bones_to_exclude.begin(), bones_to_exclude.end(), joint.name) != bones_to_exclude.end()) {
            continue;
        }
        auto* bone = pedestrian.add_skeleton_bone();
        bone->set_type(*BoneTypeOfJoint(joint.name));
        bone->mutable_position()->set_x(0.0);
        bone->mutable_position()->set_y(1.0);
        bone->mutable_position()->set_z(2.0);
        bone->mutable_orientation()->set_pitch(0.1);
        bone->mutable_orientation()->set_roll(0.1);
        bone->mutable_orientation()->set_yaw(0.1);
        stack.insert(stack.end(), joint.children.begin(), joint.children.end());
    }
    return pedestrian;
}

glm::mat4 ReferenceBonePose(const std::string& /*joint*/) { return reference::GetTransformationMatrix(MakeBones({}).skeleton_bone(0)); }

TEST(ObjectAnimationTest, JointPoseFromBoneMatchesTheReference) {
    const auto bones = MakeBones({});
    for (const auto& bone : bones.skeleton_bone()) {
        EXPECT_TRUE(AreMatricesEqual(JointPoseFromBone(bone), reference::GetTransformationMatrix(bone)));
    }
    Bone turned;
    turned.mutable_position()->set_x(0.3);
    turned.mutable_position()->set_y(-0.2);
    turned.mutable_position()->set_z(1.4);
    turned.mutable_orientation()->set_yaw(1.2);
    turned.mutable_orientation()->set_pitch(-0.4);
    turned.mutable_orientation()->set_roll(0.7);
    EXPECT_TRUE(AreMatricesEqual(JointPoseFromBone(turned), reference::GetTransformationMatrix(turned)));
}

TEST(ObjectAnimationTest, PedestrianBonesPoseTheSkin) {
    const auto model = HumanModelData();
    const std::vector<std::string> bones_to_exclude = {"Shoulder_Left", "Shoulder_Right"};
    const auto pedestrian = MakeBones(bones_to_exclude);

    const auto matrices = SkinJointMatrices(model, &pedestrian);

    const auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, ReferenceBonePose);
    ASSERT_EQ(matrices.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(ObjectAnimationTest, PartialBonesKeepTheOtherJointsAttached) {
    const auto model = HumanModelData();
    std::vector<std::string> bones_to_exclude;
    for (const auto& bone : test::HumanBones()) {
        if (bone.name != "Root" && bone.name != "Hip" && bone.name != "Lower_Spine") {
            bones_to_exclude.push_back(bone.name);
        }
    }
    const auto pedestrian = MakeBones(bones_to_exclude);

    const auto matrices = SkinJointMatrices(model, &pedestrian);

    const auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, ReferenceBonePose);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

TEST(ObjectAnimationTest, WithoutBonesTheSkinIsInRestPose) {
    // Previously the last pose was kept; now a pedestrian without bones returns to the rest pose.
    const auto model = HumanModelData();
    const osi3::MovingObject::PedestrianAttributes no_bones;

    const auto expected = test::ExpectedRestJointMatrices();
    for (const auto* pedestrian : {&no_bones, static_cast<const osi3::MovingObject::PedestrianAttributes*>(nullptr)}) {
        const auto matrices = SkinJointMatrices(model, pedestrian);
        ASSERT_EQ(matrices.size(), expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
        }
    }
}

TEST(ObjectAnimationTest, FurtherSkinsStayInRestPoseAndAreAppended) {
    auto model = HumanModelData();
    model.gltf.skins.push_back(model.gltf.skins[0]);
    model.skins = assets::LoadSkinRigs(model.gltf);
    const auto pedestrian = MakeBones({});

    const auto matrices = SkinJointMatrices(model, &pedestrian);

    ASSERT_EQ(matrices.size(), 40U);
    const auto rest = test::ExpectedRestJointMatrices();
    for (std::size_t i = 0; i < rest.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[20 + i], rest[i])) << "joint " << i;
    }
}

TEST(ObjectAnimationTest, PoseIsOnlyCreatedForAnimatedModels) {
    const assets::ModelData plain;
    const auto vehicle = MakeVehicle({1.25F, -0.7F, -0.47F});
    EXPECT_EQ(ObjectModelPose(plain, &vehicle, glm::vec3(0.0F)), nullptr);

    assets::ModelData wheeled;
    wheeled.gltf = MakeVehicleModel();
    wheeled.wheel_nodes = assets::FindWheelNodes(wheeled.gltf);
    EXPECT_EQ(ObjectModelPose(wheeled, nullptr, glm::vec3(0.0F)), nullptr);
    osi3::MovingObject without_wheel_data = vehicle;
    without_wheel_data.clear_vehicle_attributes();
    EXPECT_EQ(ObjectModelPose(wheeled, &without_wheel_data, glm::vec3(0.0F)), nullptr);
    const auto wheel_pose = ObjectModelPose(wheeled, &vehicle, glm::vec3(0.0F));
    ASSERT_NE(wheel_pose, nullptr);
    EXPECT_EQ(wheel_pose->node_overrides.size(), 3U);
    EXPECT_TRUE(wheel_pose->joint_matrices.empty());

    // Skinned models of stationary objects are drawn in their rest pose.
    const auto human = HumanModelData();
    const auto rest_pose = ObjectModelPose(human, nullptr, glm::vec3(0.0F));
    ASSERT_NE(rest_pose, nullptr);
    EXPECT_EQ(rest_pose->joint_matrices.size(), 20U);
    EXPECT_TRUE(rest_pose->node_overrides.empty());
}

}  // namespace
}  // namespace vecosim::visualization
