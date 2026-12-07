// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/wheel_nodes.h"

#include <gtest/gtest.h>

namespace vecosim::assets {
namespace {

TEST(WheelNodesTest, ClassifiesEachWheelPosition) {
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_0_0"), WheelSlot::kFrontRight);
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_0_1"), WheelSlot::kFrontLeft);
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_1_0"), WheelSlot::kRearRight);
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_1_1"), WheelSlot::kRearLeft);
}

TEST(WheelNodesTest, ClassifiesSteeringAndRotatingVariants) {
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_Steering_0_0"), WheelSlot::kFrontRight);
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_Steering_Rotating_0_1"), WheelSlot::kFrontLeft);
}

TEST(WheelNodesTest, ReturnsNoneForNonWheelOrMalformedNames) {
    EXPECT_EQ(ClassifyWheelSlotFromName("Chassis"), WheelSlot::kNone);
    EXPECT_EQ(ClassifyWheelSlotFromName(""), WheelSlot::kNone);
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_2_0"), WheelSlot::kNone);      // no such axle
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_0"), WheelSlot::kNone);        // missing wheel index
    EXPECT_EQ(ClassifyWheelSlotFromName("Grp_Wheel_0_0.001"), WheelSlot::kNone);  // the whole name must match
}

TEST(WheelNodesTest, RoleFollowsTheNameParts) {
    EXPECT_EQ(WheelNodeRoleFromName("Grp_Wheel_0_0"), WheelNodeRole::kWheel);
    EXPECT_EQ(WheelNodeRoleFromName("Grp_Wheel_Steering_0_0"), WheelNodeRole::kSteering);
    EXPECT_EQ(WheelNodeRoleFromName("Grp_Wheel_Steering_Rotating_0_0"), WheelNodeRole::kSteeringRotating);
    EXPECT_EQ(WheelNodeRoleFromName("Steering_Wheel_Rim"), WheelNodeRole::kNone);
    EXPECT_EQ(WheelNodeRoleFromName("Grp_Steering_Wheel_0"), WheelNodeRole::kNone);
}

TEST(WheelNodesTest, FindsOnlyWheelGroupsWithASlot) {
    tinygltf::Model model;
    for (const char* name : {"Grp_Root", "Grp_Wheel_0_0", "Grp_Wheel_Steering_1_1", "Grp_Wheel_Steering_Rotating_0_1", "Grp_Wheel_2_0", "Steering_Wheel_Hub"}) {
        tinygltf::Node node;
        node.name = name;
        model.nodes.push_back(node);
    }

    const auto wheels = FindWheelNodes(model);

    ASSERT_EQ(wheels.size(), 3U);
    EXPECT_EQ(wheels[0].node, 1);
    EXPECT_EQ(wheels[0].role, WheelNodeRole::kWheel);
    EXPECT_EQ(wheels[0].slot, WheelSlot::kFrontRight);
    EXPECT_EQ(wheels[1].node, 2);
    EXPECT_EQ(wheels[1].role, WheelNodeRole::kSteering);
    EXPECT_EQ(wheels[1].slot, WheelSlot::kRearLeft);
    EXPECT_EQ(wheels[2].node, 3);
    EXPECT_EQ(wheels[2].role, WheelNodeRole::kSteeringRotating);
    EXPECT_EQ(wheels[2].slot, WheelSlot::kFrontLeft);
}

}  // namespace
}  // namespace vecosim::assets
