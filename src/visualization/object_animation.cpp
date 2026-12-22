// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/object_animation.h"

#include <array>
#include <cstddef>
#include <map>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "assets/gltf_bounds.h"
#include "render/model/coordinate_frames.h"

namespace vecosim::visualization {

namespace {

using BoneType = osi3::MovingObject::PedestrianAttributes::Bone::Type;
using WheelData = osi3::MovingObject::VehicleAttributes::WheelData;

/// Number of OSI bone types (TYPE_ROOT = 0 to TYPE_FULL_FOOT_R = 19).
constexpr std::size_t kBoneTypeCount = static_cast<std::size_t>(osi3::MovingObject::PedestrianAttributes::Bone::Type_MAX) + 1;

glm::vec3 ToVec3(const osi3::Vector3d& vector) { return {static_cast<float>(vector.x()), static_cast<float>(vector.y()), static_cast<float>(vector.z())}; }

glm::mat4 OsiRotation(const osi3::Orientation3d& orientation, const bool with_pitch) {
    const float pitch = with_pitch ? static_cast<float>(orientation.pitch()) : 0.0F;
    return {render::OsiRotationMatrix(static_cast<float>(orientation.yaw()), pitch, static_cast<float>(orientation.roll()))};
}

/// A rotation given in OSI axes, as rotation of the model's glTF frame: G^-1 * R * G with G = GltfToOsiMatrix().
glm::mat4 RotationInGltfFrame(const glm::mat4& osi_rotation) {
    const glm::mat4 gltf_to_osi = render::GltfToOsiMatrix();
    return glm::transpose(gltf_to_osi) * osi_rotation * gltf_to_osi;  // G is a rotation: its inverse is its transpose
}

assets::WheelSlot SlotOf(const WheelData& wheel) {
    // OSI counts axles from the front and the wheels of an axle from right to left.
    if (wheel.axle() > 1 || wheel.index() > 1) {
        return assets::WheelSlot::kNone;
    }
    if (wheel.axle() == 0) {
        return wheel.index() == 0 ? assets::WheelSlot::kFrontRight : assets::WheelSlot::kFrontLeft;
    }
    return wheel.index() == 0 ? assets::WheelSlot::kRearRight : assets::WheelSlot::kRearLeft;
}

const WheelData* FindWheel(const osi3::MovingObject::VehicleAttributes& attributes, const assets::WheelSlot slot) {
    const WheelData* found = nullptr;
    for (const auto& wheel : attributes.wheel_data()) {
        if (SlotOf(wheel) == slot) {
            found = &wheel;  // the last entry counts
        }
    }
    return found;
}

std::optional<render::NodeOverride> WheelNodeOverride(const assets::WheelNode& node, const WheelData& wheel, const glm::vec3& model_origin_offset) {
    switch (node.role) {
        case assets::WheelNodeRole::kWheel: {
            if (!wheel.has_position()) {
                return std::nullopt;
            }
            // In the world: T(object position + R * wheel position) * R * G. Relative to the model matrix
            // T(object position) * R * T(origin offset) * G this is G^-1 * T(wheel position - origin offset) * G.
            const glm::vec3 offset = render::OsiToGltf(ToVec3(wheel.position()) - model_origin_offset);
            return render::NodeOverride {node.node, render::NodeOverrideMode::kReplace, glm::translate(glm::mat4(1.0F), offset)};
        }
        case assets::WheelNodeRole::kSteering:
            return render::NodeOverride {node.node, render::NodeOverrideMode::kMultiply, RotationInGltfFrame(OsiRotation(wheel.orientation(), false))};
        case assets::WheelNodeRole::kSteeringRotating:
            return render::NodeOverride {node.node, render::NodeOverrideMode::kMultiply, RotationInGltfFrame(OsiRotation(wheel.orientation(), true))};
        case assets::WheelNodeRole::kNone:
        default:
            return std::nullopt;
    }
}

}  // namespace

glm::vec3 ModelOriginOffset(const float height, const assets::ModelOrigin origin) {
    return origin == assets::ModelOrigin::kGroundCenter ? glm::vec3(0.0F, 0.0F, -height * 0.5F) : glm::vec3(0.0F);
}

std::vector<render::NodeOverride> WheelNodeOverrides(const std::vector<assets::WheelNode>& wheel_nodes, const osi3::MovingObject::VehicleAttributes& attributes,
                                                     const glm::vec3& model_origin_offset) {
    std::vector<render::NodeOverride> overrides;
    if (attributes.wheel_data().empty()) {
        return overrides;
    }
    for (const auto& node : wheel_nodes) {
        const WheelData* wheel = FindWheel(attributes, node.slot);
        if (wheel == nullptr) {
            continue;
        }
        if (auto node_override = WheelNodeOverride(node, *wheel, model_origin_offset)) {
            overrides.push_back(*node_override);
        }
    }
    return overrides;
}

std::optional<BoneType> BoneTypeOfJoint(const std::string& joint_name) {
    using Bone = osi3::MovingObject::PedestrianAttributes::Bone;
    // The joint names of OpenMATERIAL 3D 1.1, which also lists the bone type of each joint.
    static const std::map<std::string, BoneType> kBoneOfJoint {
        {"Root", Bone::TYPE_ROOT},
        {"Hip", Bone::TYPE_HIP},
        {"Lower_Spine", Bone::TYPE_LOWER_SPINE},
        {"Upper_Spine", Bone::TYPE_UPPER_SPINE},
        {"Neck", Bone::TYPE_NECK},
        {"Head", Bone::TYPE_HEAD},
        {"Shoulder_Left", Bone::TYPE_SHOULDER_L},
        {"Shoulder_Right", Bone::TYPE_SHOULDER_R},
        {"Upper_Arm_Left", Bone::TYPE_UPPER_ARM_L},
        {"Upper_Arm_Right", Bone::TYPE_UPPER_ARM_R},
        {"Lower_Arm_Left", Bone::TYPE_LOWER_ARM_L},
        {"Lower_Arm_Right", Bone::TYPE_LOWER_ARM_R},
        {"Hand_Left", Bone::TYPE_FULL_HAND_L},
        {"Hand_Right", Bone::TYPE_FULL_HAND_R},
        {"Upper_Leg_Left", Bone::TYPE_UPPER_LEG_L},
        {"Upper_Leg_Right", Bone::TYPE_UPPER_LEG_R},
        {"Lower_Leg_Left", Bone::TYPE_LOWER_LEG_L},
        {"Lower_Leg_Right", Bone::TYPE_LOWER_LEG_R},
        {"Foot_Left", Bone::TYPE_FULL_FOOT_L},
        {"Foot_Right", Bone::TYPE_FULL_FOOT_R},
    };
    const auto found = kBoneOfJoint.find(joint_name);
    if (found == kBoneOfJoint.end()) {
        return std::nullopt;
    }
    return found->second;
}

glm::mat4 JointPoseFromBone(const osi3::MovingObject::PedestrianAttributes::Bone& bone) {
    const glm::mat4 osi_pose = glm::translate(glm::mat4(1.0F), ToVec3(bone.position())) * OsiRotation(bone.orientation(), true);
    return glm::transpose(render::GltfToOsiMatrix()) * osi_pose;
}

glm::mat4 RetargetedJointPose(const osi3::MovingObject::PedestrianAttributes::Bone& bone, const glm::mat4& parent_pose, const glm::mat4& rest_local) {
    const glm::vec3 position(parent_pose * rest_local[3]);
    return glm::translate(glm::mat4(1.0F), position) * glm::transpose(render::GltfToOsiMatrix()) * OsiRotation(bone.orientation(), true);
}

namespace {

using BoneOfType = std::array<const osi3::MovingObject::PedestrianAttributes::Bone*, kBoneTypeCount>;

/**
 * The first bone of each type, indexed by type. The root bone is left out: OSI gives the positions and orientations of
 * all bones in the frame of the root (PedestrianAttributes::bbcenter_to_root), so the root bone is that frame and
 * carries no pose of its own. OpenMATERIAL 3D places the Root joint at the model origin with the model's axes, so it
 * stays in its rest pose, and the hip carries the motion of the body.
 */
BoneOfType BonesByType(const osi3::MovingObject::PedestrianAttributes& pedestrian) {
    BoneOfType bone_of_type {};
    for (const auto& bone : pedestrian.skeleton_bone()) {
        const auto type = static_cast<std::size_t>(bone.type());
        if (bone.type() != osi3::MovingObject::PedestrianAttributes::Bone::TYPE_ROOT && type < bone_of_type.size() && bone_of_type.at(type) == nullptr) {
            bone_of_type.at(type) = &bone;
        }
    }
    return bone_of_type;
}

/// The local transform of a joint's node, or identity for an invalid node index.
glm::mat4 RestLocalTransform(const assets::SkinRig& rig, const tinygltf::Model& model, const std::size_t joint) {
    const int node = rig.joints[joint];
    glm::mat4 local(1.0F);
    if (node >= 0 && static_cast<std::size_t>(node) < model.nodes.size()) {
        local = assets::NodeTransform(model.nodes[static_cast<std::size_t>(node)], glm::mat4(1.0F));
    }
    return local;
}

/**
 * Poses of the joints that have a bone, for assets::PoseJointMatrices(). Walks the joints from the first one (the
 * skeleton root), as assets::PoseJointMatrices() does, and keeps the pose of every joint in the model frame, so that a
 * joint with a bone is placed at the end of its parent's posed bone. The hip and the first joint take the position of
 * their bone: the hip carries the motion of the pelvis.
 */
std::vector<std::optional<glm::mat4>> RetargetedJointPoses(const assets::SkinRig& rig, const tinygltf::Model& model, const BoneOfType& bone_of_type) {
    using Bone = osi3::MovingObject::PedestrianAttributes::Bone;
    std::vector<std::optional<glm::mat4>> joint_poses(rig.joints.size());
    if (rig.joints.empty()) {
        return joint_poses;
    }
    // The pose of every visited joint in the model frame, with or without a bone (as assets::PoseJointMatrices()).
    std::vector<glm::mat4> global(rig.joints.size(), glm::mat4(1.0F));
    std::vector<bool> visited(rig.joints.size(), false);
    constexpr int kNoParent = -1;
    std::vector<std::pair<int, int>> pending {{0, kNoParent}};  // joint, parent joint
    while (!pending.empty()) {
        const auto [joint, parent] = pending.back();
        pending.pop_back();
        const auto index = static_cast<std::size_t>(joint);
        if (visited[index]) {
            continue;  // a joint listed as child of several joints in a malformed file
        }
        visited[index] = true;
        const auto bone_type = index < rig.joint_names.size() ? BoneTypeOfJoint(rig.joint_names[index]) : std::nullopt;
        const Bone* bone = bone_type ? bone_of_type.at(static_cast<std::size_t>(*bone_type)) : nullptr;
        if (parent == kNoParent) {
            global[index] = bone != nullptr ? JointPoseFromBone(*bone) : rig.rest_joint_matrices[index] * rig.bind_matrices[index];
        } else {
            const glm::mat4& parent_pose = global[static_cast<std::size_t>(parent)];
            const glm::mat4 rest_local = RestLocalTransform(rig, model, index);
            if (bone == nullptr) {
                global[index] = parent_pose * rest_local;
            } else if (bone->type() == Bone::TYPE_HIP) {
                global[index] = JointPoseFromBone(*bone);
            } else {
                global[index] = RetargetedJointPose(*bone, parent_pose, rest_local);
            }
        }
        if (bone != nullptr) {
            joint_poses[index] = global[index];
        }
        const auto& children = rig.joint_children[index];
        for (auto child = children.rbegin(); child != children.rend(); ++child) {
            pending.emplace_back(*child, joint);
        }
    }
    return joint_poses;
}

}  // namespace

std::vector<glm::mat4> SkinJointMatrices(const assets::ModelData& model, const osi3::MovingObject::PedestrianAttributes* pedestrian) {
    std::vector<glm::mat4> matrices;
    for (std::size_t skin = 0; skin < model.skins.size(); ++skin) {
        const assets::SkinRig& rig = model.skins[skin];
        if (skin == 0 && pedestrian != nullptr && !pedestrian->skeleton_bone().empty()) {
            const auto joint_poses = RetargetedJointPoses(rig, model.gltf, BonesByType(*pedestrian));
            const auto posed = assets::PoseJointMatrices(rig, model.gltf, joint_poses);
            matrices.insert(matrices.end(), posed.begin(), posed.end());
        } else {
            matrices.insert(matrices.end(), rig.rest_joint_matrices.begin(), rig.rest_joint_matrices.end());
        }
    }
    return matrices;
}

std::shared_ptr<const render::ModelPose> ObjectModelPose(const assets::ModelData& model, const osi3::MovingObject* object, const glm::vec3& model_origin_offset) {
    if (model.skins.empty() && (model.wheel_nodes.empty() || object == nullptr)) {
        return nullptr;
    }
    auto pose = std::make_shared<render::ModelPose>();
    if (object != nullptr && object->has_vehicle_attributes()) {
        pose->node_overrides = WheelNodeOverrides(model.wheel_nodes, object->vehicle_attributes(), model_origin_offset);
    }
    if (!model.skins.empty()) {
        const bool has_pedestrian = object != nullptr && object->has_pedestrian_attributes();
        pose->joint_matrices = SkinJointMatrices(model, has_pedestrian ? &object->pedestrian_attributes() : nullptr);
    }
    if (pose->node_overrides.empty() && pose->joint_matrices.empty()) {
        return nullptr;
    }
    return pose;
}

}  // namespace vecosim::visualization
