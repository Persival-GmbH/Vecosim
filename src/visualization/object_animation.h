// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_OBJECT_ANIMATION_H_
#define VECOSIM_VISUALIZATION_OBJECT_ANIMATION_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "osi_object.pb.h"
#include <glm/glm.hpp>

#include "assets/asset_loader.h"
#include "assets/skin_rig.h"
#include "assets/wheel_nodes.h"
#include "render/model/model_pose.h"

namespace vecosim::visualization {

/**
 * @brief Where the origin of a model lies relative to the object position (the center of its bounding box).
 * @param height Object height (OSI dimension).
 * @param origin Origin convention of the model.
 * @return The offset in the object frame: half the height down for models with their origin on the ground, else 0.
 */
glm::vec3 ModelOriginOffset(float height, assets::ModelOrigin origin);

/**
 * @brief Moves the wheel group nodes of a vehicle model as the OSI wheel data says.
 *
 * Per wheel group node, with the OSI WheelData of its wheel (matched by axle and index; the last entry counts):
 * - `Grp_Wheel_*` is placed at WheelData.position, the vector from the bounding box center to the wheel center in the
 *   vehicle frame, with the vehicle's orientation (replacing the transforms of its parents);
 * - `Grp_Wheel_Steering_*` is turned by WheelData.orientation without its pitch (steering and camber);
 * - `Grp_Wheel_Steering_Rotating_*` is turned by the full WheelData.orientation (including the spin).
 *
 * A wheel without WheelData, and a `Grp_Wheel_*` node whose WheelData has no position, keeps the transform of the
 * model file. Rotation rate and wheel radius are not used.
 *
 * @param wheel_nodes The wheel group nodes of the model.
 * @param attributes The vehicle attributes of the object.
 * @param model_origin_offset The model origin relative to the object position, see ModelOriginOffset().
 * @return The overrides, in the model's glTF frame.
 */
std::vector<render::NodeOverride> WheelNodeOverrides(const std::vector<assets::WheelNode>& wheel_nodes, const osi3::MovingObject::VehicleAttributes& attributes,
                                                     const glm::vec3& model_origin_offset);

/**
 * @brief The OSI bone type of a joint of an OpenMATERIAL 3D human model, by the joint's node name.
 *
 * Uses the joint names of OpenMATERIAL 3D 1.1, where `Hand_Left`, `Hand_Right`, `Foot_Left` and `Foot_Right` stand for
 * the bone types TYPE_FULL_HAND_* and TYPE_FULL_FOOT_*. Eyes, fingers, thumbs and toes have no bone type.
 *
 * @param joint_name Node name of the joint, e.g. "Upper_Arm_Left".
 * @return The bone type, or no value if no OSI bone animates the joint.
 */
std::optional<osi3::MovingObject::PedestrianAttributes::Bone::Type> BoneTypeOfJoint(const std::string& joint_name);

/**
 * @brief Pose of a joint from an OSI bone, in the model's glTF frame.
 *
 * The bone position and orientation are taken as the pose of the joint relative to the model origin, in OSI axes
 * (x forward, y left, z up); the joint's own axes follow the OSI bone axes. In the glTF frame this is
 * inverse(GltfToOsiMatrix()) * T(position) * R(orientation).
 *
 * @param bone The bone.
 * @return The transform from joint space to the model's glTF frame.
 */
glm::mat4 JointPoseFromBone(const osi3::MovingObject::PedestrianAttributes::Bone& bone);

/**
 * @brief Pose of a joint from the orientation of an OSI bone, at the end of its parent's bone in the model.
 *
 * The joint is placed where its rest offset from the parent joint ends in the posed parent: the sender's bone
 * positions, and so its bone lengths, are not used. The joint's axes follow the bone orientation, as in
 * JointPoseFromBone(). If the bone positions fit the model's skeleton, both give the same pose.
 *
 * @param bone The bone; only its orientation is used.
 * @param parent_pose Pose of the parent joint in the model's glTF frame.
 * @param rest_local Local transform of the joint's node relative to its parent joint (the rest pose of the model).
 * @return The transform from joint space to the model's glTF frame.
 */
glm::mat4 RetargetedJointPose(const osi3::MovingObject::PedestrianAttributes::Bone& bone, const glm::mat4& parent_pose, const glm::mat4& rest_local);

/**
 * @brief Joint matrices of all skins of a model, for render::ModelPose::joint_matrices.
 *
 * The first skin is posed by the bones of the pedestrian attributes, walking the joints from the skeleton root. Every
 * joint whose name maps to the type of a bone (BoneTypeOfJoint(); the first bone of a type counts) takes the bone's
 * orientation. The hip and the first joint also take the bone's position (JointPoseFromBone()); every other joint
 * keeps the model's own bone length to its parent (RetargetedJointPose()), since senders need not know the exact
 * skeleton of the model. The root bone is not used: OSI gives all bones in the frame of the root, so it carries no
 * pose, and the Root joint, which OpenMATERIAL 3D places at the model origin with the model's axes, keeps its rest
 * pose. Joints without a bone follow their parents (assets::PoseJointMatrices()). Without pedestrian attributes or
 * bones, and for all further skins, the joints are in their rest pose.
 *
 * @param model The model with its skins.
 * @param pedestrian The pedestrian attributes of the object, or nullptr.
 * @return The joint matrices of all skins, concatenated in skin order.
 */
std::vector<glm::mat4> SkinJointMatrices(const assets::ModelData& model, const osi3::MovingObject::PedestrianAttributes* pedestrian);

/**
 * @brief The animation state of an object's model: wheel nodes and skins.
 * @param model The model.
 * @param object The moving object it stands for, or nullptr for stationary objects and the environment (skins in rest
 *   pose, wheels as modeled).
 * @param model_origin_offset The model origin relative to the object position, see ModelOriginOffset().
 * @return The pose, or null if the model has nothing to animate.
 */
std::shared_ptr<const render::ModelPose> ObjectModelPose(const assets::ModelData& model, const osi3::MovingObject* object, const glm::vec3& model_origin_offset);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_OBJECT_ANIMATION_H_
