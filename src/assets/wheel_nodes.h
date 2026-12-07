// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_WHEEL_NODES_H_
#define VECOSIM_ASSETS_WHEEL_NODES_H_

#include <cstdint>
#include <string>
#include <vector>

#include "assets/gltf_model.h"

namespace vecosim::assets {

/**
 * @brief The wheel a node of a vehicle model belongs to, following OSI's wheel numbering.
 *
 * OSI counts axles from the front (axle 0) and the wheels of an axle from right to left (index 0 is the right wheel).
 */
enum class WheelSlot : std::uint8_t {
    kNone,        ///< Not a wheel node, or a wheel other than the four below.
    kFrontRight,  ///< Axle 0, index 0.
    kFrontLeft,   ///< Axle 0, index 1.
    kRearRight,   ///< Axle 1, index 0.
    kRearLeft     ///< Axle 1, index 1.
};

/**
 * @brief How a wheel group node of an OpenMATERIAL 3D vehicle model is animated.
 *
 * Vehicle models group each wheel as `Grp_Wheel_<axle>_<index>` (placed at the wheel center), with the child groups
 * `Grp_Wheel_Steering_<axle>_<index>` (turns with the steering angle) and `Grp_Wheel_Steering_Rotating_<axle>_<index>`
 * (turns with the steering angle and spins with the wheel).
 */
enum class WheelNodeRole : std::uint8_t {
    kNone,             ///< Not a wheel group node.
    kWheel,            ///< `Grp_Wheel_*`: placed at the wheel position, with the vehicle's orientation.
    kSteering,         ///< `Grp_Wheel_Steering_*`: turned by the wheel orientation without its pitch (spin).
    kSteeringRotating  ///< `Grp_Wheel_Steering_Rotating_*`: turned by the full wheel orientation.
};

/**
 * @brief A wheel group node of a model.
 */
struct WheelNode {
    int node = -1;                              ///< Index of the node in the glTF model.
    WheelNodeRole role = WheelNodeRole::kNone;  ///< How the node is animated.
    WheelSlot slot = WheelSlot::kNone;          ///< The wheel whose OSI data animates it.
};

/**
 * @brief Classifies a node by the wheel it belongs to.
 *
 * The whole name must match `Grp_Wheel_<axle>_<index>`, optionally with `Steering_` or `Steering_Rotating_` after
 * `Grp_Wheel_`, where axle and index are single digits. Only the four wheels of the first two axles are recognized.
 *
 * @param node_name The node name.
 * @return The wheel, or kNone.
 */
WheelSlot ClassifyWheelSlotFromName(const std::string& node_name);

/**
 * @brief Classifies a node by how it is animated, from the parts of its name.
 *
 * A name containing `Grp_Wheel` and `Steering_Rotating` is kSteeringRotating, one containing `Grp_Wheel` and `Steering`
 * is kSteering, any other one containing `Grp_Wheel` is kWheel.
 *
 * @param node_name The node name.
 * @return The role, or kNone.
 */
WheelNodeRole WheelNodeRoleFromName(const std::string& node_name);

/**
 * @brief Finds the wheel group nodes of a model that OSI wheel data can animate.
 * @param model The glTF model.
 * @return The nodes with a role and a wheel slot, in node order.
 */
std::vector<WheelNode> FindWheelNodes(const tinygltf::Model& model);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_WHEEL_NODES_H_
