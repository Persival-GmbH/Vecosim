// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/object_animation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <gtest/gtest.h>

#include "assets/skin_rig.h"
#include "render/model/coordinate_frames.h"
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

// Name of the OSI enum value that a joint name stands for, e.g. "Upper_Arm_Left" -> "TYPE_UPPER_ARM_L". OpenMATERIAL
// 3D 1.1 maps hands and feet to the full hand and foot bones: "Hand_Left" -> "TYPE_FULL_HAND_L".
std::string EnumNameOfJoint(std::string name) {
    if (name.rfind("Hand_", 0) == 0 || name.rfind("Foot_", 0) == 0) {
        name = "Full_" + name;
    }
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
    EXPECT_EQ(BoneTypeOfJoint("Hand_Left"), Bone::TYPE_FULL_HAND_L);
    EXPECT_EQ(BoneTypeOfJoint("Hand_Right"), Bone::TYPE_FULL_HAND_R);
    EXPECT_EQ(BoneTypeOfJoint("Foot_Left"), Bone::TYPE_FULL_FOOT_L);
    EXPECT_EQ(BoneTypeOfJoint("Foot_Right"), Bone::TYPE_FULL_FOOT_R);
    // Joints without an OSI bone follow their parents.
    for (const char* name : {"Eye_Left", "Eye_Right", "Full_Fingers_Left", "Full_Thumb_Right", "Full_Toes_Left", "Full_Hand_Left", "Full_Foot_Right"}) {
        EXPECT_FALSE(BoneTypeOfJoint(name).has_value()) << name;
    }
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

    auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, ReferenceBonePose);
    expected[0] = test::ExpectedRestJointMatrices()[0];  // the root bone is the OSI reference frame: Root keeps its rest pose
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

    auto expected = test::ExpectedPosedJointMatrices(bones_to_exclude, ReferenceBonePose);
    expected[0] = test::ExpectedRestJointMatrices()[0];  // the root bone is the OSI reference frame: Root keeps its rest pose
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << "joint " << i;
    }
}

// A human skeleton with a real rest pose and real inverse bind matrices, for retargeting. Joints are given in OSI axes
// relative to the model origin; the left side is mirrored to the right.
struct RestJoint {
    std::string name;
    int parent;                ///< Index of the parent joint, -1 for the root.
    glm::vec3 position;        ///< Rest position (OSI axes, meters).
    glm::vec3 yaw_pitch_roll;  ///< Rest orientation (radians).
};

std::vector<RestJoint> RestSkeleton() {
    std::vector<RestJoint> joints {
        {"Root", -1, {0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}},          // joint 0
        {"Hip", 0, {0.0F, 0.0F, 0.95F}, {0.0F, 0.0F, 0.0F}},           // joint 1
        {"Lower_Spine", 1, {0.0F, 0.0F, 1.05F}, {0.0F, 0.05F, 0.0F}},  // joint 2
        {"Upper_Spine", 2, {0.0F, 0.0F, 1.3F}, {0.0F, -0.05F, 0.0F}},  // joint 3
        {"Neck", 3, {0.0F, 0.0F, 1.5F}, {0.0F, 0.1F, 0.0F}},           // joint 4
        {"Head", 4, {0.02F, 0.0F, 1.6F}, {0.0F, 0.0F, 0.0F}},          // joint 5
    };
    const std::vector<RestJoint> left {
        {"Eye_Left", 5, {0.09F, 0.03F, 1.68F}, {0.0F, 0.0F, 0.0F}},            // eye
        {"Shoulder_Left", 3, {0.0F, 0.05F, 1.45F}, {0.0F, 0.0F, -1.4F}},       // shoulder
        {"Upper_Arm_Left", -1, {0.0F, 0.18F, 1.42F}, {0.1F, 0.0F, -2.6F}},     // upper arm
        {"Lower_Arm_Left", -1, {0.0F, 0.32F, 1.18F}, {0.0F, 0.2F, -2.7F}},     // lower arm
        {"Hand_Left", -1, {0.0F, 0.42F, 0.95F}, {0.0F, 0.0F, -2.8F}},          // hand
        {"Full_Fingers_Left", -1, {0.0F, 0.46F, 0.86F}, {0.0F, 0.0F, -2.9F}},  // fingers
        {"Full_Thumb_Left", -2, {0.03F, 0.45F, 0.9F}, {0.3F, 0.0F, -2.5F}},    // thumb
        {"Upper_Leg_Left", 1, {0.0F, 0.1F, 0.9F}, {0.0F, 0.0F, 3.1F}},         // upper leg
        {"Lower_Leg_Left", -1, {0.0F, 0.1F, 0.5F}, {0.0F, -0.05F, 3.1F}},      // lower leg
        {"Foot_Left", -1, {0.0F, 0.1F, 0.08F}, {0.0F, 1.2F, 0.0F}},            // foot
        {"Full_Toes_Left", -1, {0.15F, 0.1F, 0.02F}, {0.0F, 1.5F, 0.0F}},      // toes
    };
    // A parent of -1 means the joint listed before, -2 the one before that (on the same side).
    for (const float side : {1.0F, -1.0F}) {
        const auto first = static_cast<int>(joints.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            RestJoint joint = left[i];
            if (side < 0.0F) {
                joint.name.replace(joint.name.rfind("_Left"), 5, "_Right");
                joint.position.y = -joint.position.y;
                joint.yaw_pitch_roll.x = -joint.yaw_pitch_roll.x;
                joint.yaw_pitch_roll.z = -joint.yaw_pitch_roll.z;
            }
            if (joint.parent < 0) {
                joint.parent = first + static_cast<int>(i) + joint.parent;
            }
            joints.push_back(joint);
        }
    }
    return joints;
}

Bone MakeBone(const Bone::Type type, const glm::vec3& position, const glm::vec3& yaw_pitch_roll) {
    Bone bone;
    bone.set_type(type);
    bone.mutable_position()->set_x(position.x);
    bone.mutable_position()->set_y(position.y);
    bone.mutable_position()->set_z(position.z);
    bone.mutable_orientation()->set_yaw(yaw_pitch_roll.x);
    bone.mutable_orientation()->set_pitch(yaw_pitch_roll.y);
    bone.mutable_orientation()->set_roll(yaw_pitch_roll.z);
    return bone;
}

/// Pose of a joint in the glTF frame, from the independent reference implementation.
glm::mat4 ReferencePose(const glm::vec3& position, const glm::vec3& yaw_pitch_roll) {
    return reference::GetTransformationMatrix(MakeBone(Bone::TYPE_ROOT, position, yaw_pitch_roll));
}

/// The skeleton as skinned model: one node per joint (node index = joint index) and one skin over all of them.
assets::ModelData RiggedHumanModelData() {
    const auto skeleton = RestSkeleton();
    std::vector<glm::mat4> global;
    global.reserve(skeleton.size());
    std::vector<float> inverse_bind_values;
    tinygltf::Model gltf;
    tinygltf::Skin skin;
    for (std::size_t i = 0; i < skeleton.size(); ++i) {
        const auto& joint = skeleton[i];
        global.push_back(ReferencePose(joint.position, joint.yaw_pitch_roll));
        const glm::mat4 local = joint.parent < 0 ? global.back() : glm::inverse(global[static_cast<std::size_t>(joint.parent)]) * global.back();
        tinygltf::Node node;
        node.name = joint.name;
        const float* local_values = glm::value_ptr(local);
        node.matrix.assign(local_values, local_values + 16);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): 16 floats of a glm::mat4
        gltf.nodes.push_back(node);
        if (joint.parent >= 0) {
            gltf.nodes[static_cast<std::size_t>(joint.parent)].children.push_back(static_cast<int>(i));
        }
        skin.joints.push_back(static_cast<int>(i));
        const glm::mat4 inverse_bind = glm::inverse(global.back());
        const float* inverse_bind_ptr = glm::value_ptr(inverse_bind);
        inverse_bind_values.insert(inverse_bind_values.end(), inverse_bind_ptr, inverse_bind_ptr + 16);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): as above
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
    accessor.count = skeleton.size();
    skin.inverseBindMatrices = 0;
    gltf.buffers.push_back(buffer);
    gltf.bufferViews.push_back(view);
    gltf.accessors.push_back(accessor);
    gltf.skins.push_back(skin);
    tinygltf::Scene scene;
    scene.nodes = {0};
    gltf.scenes.push_back(scene);
    assets::ModelData model;
    model.gltf = gltf;
    model.skins = assets::LoadSkinRigs(model.gltf);
    return model;
}

/// Orientation of each joint in a walk pose: the rest orientation turned a little, differently for every joint except
/// the root, which is the OSI reference frame of all bones.
std::vector<glm::vec3> WalkOrientations() {
    const auto skeleton = RestSkeleton();
    std::vector<glm::vec3> orientations {skeleton[0].yaw_pitch_roll};
    for (std::size_t i = 1; i < skeleton.size(); ++i) {
        const auto phase = static_cast<float>(i);
        orientations.push_back(skeleton[i].yaw_pitch_roll + glm::vec3(0.1F * std::sin(phase), 0.3F * std::cos(phase), 0.2F * std::sin(2.0F * phase)));
    }
    return orientations;
}

/**
 * OSI bones of the joints that have a bone type, with the given orientations. The root is placed at its rest position,
 * the hip at its rest position plus sway; every other joint at the end of its parent's bone, with the rest bone vector scaled by
 * bone_scale, as a sender with a skeleton of other proportions would place it.
 */
osi3::MovingObject::PedestrianAttributes SenderBones(const std::vector<glm::vec3>& orientations, const float bone_scale, const glm::vec3& sway) {
    const auto skeleton = RestSkeleton();
    const auto rotation = [](const glm::vec3& yaw_pitch_roll) { return render::OsiRotationMatrix(yaw_pitch_roll.x, yaw_pitch_roll.y, yaw_pitch_roll.z); };
    std::vector<glm::vec3> positions(skeleton.size());
    osi3::MovingObject::PedestrianAttributes pedestrian;
    for (std::size_t i = 0; i < skeleton.size(); ++i) {
        const auto& joint = skeleton[i];
        const auto type = BoneTypeOfJoint(joint.name);
        if (joint.parent < 0) {
            positions[i] = joint.position;
        } else if (type && *type == Bone::TYPE_HIP) {
            positions[i] = joint.position + sway;
        } else {
            const auto parent = static_cast<std::size_t>(joint.parent);
            const glm::vec3 rest_offset = glm::transpose(rotation(skeleton[parent].yaw_pitch_roll)) * (joint.position - skeleton[parent].position);
            positions[i] = positions[parent] + rotation(orientations[parent]) * (bone_scale * rest_offset);
        }
        if (type) {
            *pedestrian.add_skeleton_bone() = MakeBone(*type, positions[i], orientations[i]);
        }
    }
    return pedestrian;
}

/// How far the hip of the walk pose is moved from their rest positions.
const glm::vec3 kWalkSway(0.3F, -0.1F, 0.02F);

/// Index of the joint that a bone type animates.
std::size_t JointOfBone(const std::vector<RestJoint>& skeleton, const Bone::Type type) {
    const auto found = std::find_if(skeleton.begin(), skeleton.end(), [type](const RestJoint& joint) { return BoneTypeOfJoint(joint.name) == type; });
    return static_cast<std::size_t>(found - skeleton.begin());
}

/// Position of each joint in the model's glTF frame after posing: joint matrix times bind matrix.
std::vector<glm::vec3> PosedJointPositions(const assets::SkinRig& rig, const std::vector<glm::mat4>& joint_matrices) {
    std::vector<glm::vec3> positions;
    for (std::size_t i = 0; i < rig.joints.size(); ++i) {
        positions.emplace_back((joint_matrices[i] * rig.bind_matrices[i])[3]);
    }
    return positions;
}

TEST(ObjectAnimationTest, BonesInTheRestPoseKeepTheModelInItsRestPose) {
    const auto model = RiggedHumanModelData();
    const auto skeleton = RestSkeleton();
    std::vector<glm::vec3> rest_orientations;
    rest_orientations.reserve(skeleton.size());
    for (const auto& joint : skeleton) {
        rest_orientations.push_back(joint.yaw_pitch_roll);
    }
    const auto pedestrian = SenderBones(rest_orientations, 1.0F, glm::vec3(0.0F));

    const auto matrices = SkinJointMatrices(model, &pedestrian);

    // Hands, feet, fingers, thumbs, toes and eyes included: every joint matrix is the identity of the rest pose.
    ASSERT_EQ(matrices.size(), skeleton.size());
    for (std::size_t i = 0; i < matrices.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], glm::mat4(1.0F))) << skeleton[i].name;
    }
}

TEST(ObjectAnimationTest, BonesWithTheModelsBoneLengthsArePlacedAtTheirPositions) {
    const auto model = RiggedHumanModelData();
    const auto skeleton = RestSkeleton();
    const auto pedestrian = SenderBones(WalkOrientations(), 1.0F, kWalkSway);

    const auto matrices = SkinJointMatrices(model, &pedestrian);

    // As before the retargeting: a joint with a bone is posed by the bone's position and orientation.
    ASSERT_EQ(matrices.size(), skeleton.size());
    for (const auto& bone : pedestrian.skeleton_bone()) {
        const auto joint = JointOfBone(skeleton, bone.type());
        EXPECT_TRUE(AreMatricesEqual(matrices[joint], JointPoseFromBone(bone) * model.skins[0].inverse_bind_matrices[joint])) << skeleton[joint].name;
    }
}

TEST(ObjectAnimationTest, BonesOfASkeletonWithOtherBoneLengthsKeepTheModelsBoneLengths) {
    const auto model = RiggedHumanModelData();
    const auto skeleton = RestSkeleton();
    const auto orientations = WalkOrientations();
    const auto own_lengths = SenderBones(orientations, 1.0F, kWalkSway);
    const auto longer_bones = SenderBones(orientations, 1.1F, kWalkSway);

    const auto expected = SkinJointMatrices(model, &own_lengths);
    const auto matrices = SkinJointMatrices(model, &longer_bones);

    ASSERT_EQ(matrices.size(), expected.size());
    for (std::size_t i = 0; i < matrices.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << skeleton[i].name;
    }
    // Every bone keeps its rest length. The hip is placed by its bone, relative to the root.
    const auto posed = PosedJointPositions(model.skins[0], matrices);
    const auto rest = PosedJointPositions(model.skins[0], model.skins[0].rest_joint_matrices);
    for (std::size_t i = 2; i < skeleton.size(); ++i) {
        const auto parent = static_cast<std::size_t>(skeleton[i].parent);
        EXPECT_NEAR(glm::distance(posed[i], posed[parent]), glm::distance(rest[i], rest[parent]), 1e-5F) << skeleton[i].name;
    }
}

TEST(ObjectAnimationTest, TheRootBoneIsNotUsed) {
    const auto model = RiggedHumanModelData();
    const auto skeleton = RestSkeleton();
    const auto expected_pedestrian = SenderBones(WalkOrientations(), 1.0F, kWalkSway);
    auto pedestrian = expected_pedestrian;
    for (auto& bone : *pedestrian.mutable_skeleton_bone()) {
        if (bone.type() == Bone::TYPE_ROOT) {
            bone = MakeBone(Bone::TYPE_ROOT, {0.5F, -0.4F, 0.3F}, {0.7F, 0.2F, -0.3F});
        }
    }

    const auto expected = SkinJointMatrices(model, &expected_pedestrian);
    const auto matrices = SkinJointMatrices(model, &pedestrian);

    // OSI gives all bones in the frame of the root, so the root bone carries no pose: Root stays in its rest pose, and
    // the rest of the body does not depend on the root bone.
    ASSERT_EQ(matrices.size(), skeleton.size());
    EXPECT_TRUE(AreMatricesEqual(matrices[0], glm::mat4(1.0F)));
    for (std::size_t i = 0; i < matrices.size(); ++i) {
        EXPECT_TRUE(AreMatricesEqual(matrices[i], expected[i])) << skeleton[i].name;
    }
}

TEST(ObjectAnimationTest, RetargetedJointPoseUsesOnlyTheBoneOrientation) {
    const Bone bone = MakeBone(Bone::TYPE_LOWER_ARM_L, {5.0F, 6.0F, 7.0F}, {0.4F, -0.3F, 1.1F});
    const glm::mat4 parent_pose = ReferencePose({0.2F, 0.3F, 1.2F}, {0.1F, 0.2F, -0.5F});
    const glm::mat4 rest_local = glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 0.25F, 0.0F));

    const glm::mat4 pose = RetargetedJointPose(bone, parent_pose, rest_local);

    // At the end of the parent's bone, with the axes of the bone.
    const glm::mat4 expected_at_bone_position = JointPoseFromBone(bone);
    EXPECT_TRUE(AreMatricesEqual(glm::mat4(glm::mat3(pose)), glm::mat4(glm::mat3(expected_at_bone_position))));
    const glm::vec3 position(pose[3]);
    const glm::vec3 expected_position(parent_pose * glm::vec4(0.0F, 0.25F, 0.0F, 1.0F));
    EXPECT_NEAR(glm::distance(position, expected_position), 0.0F, 1e-6F);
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
