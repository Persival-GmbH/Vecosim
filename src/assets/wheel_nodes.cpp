// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/wheel_nodes.h"

#include <regex>

namespace vecosim::assets {

namespace {

constexpr const char* kWheelGroup = "Grp_Wheel";

bool Contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

}  // namespace

WheelSlot ClassifyWheelSlotFromName(const std::string& node_name) {
    static const std::regex kWheelNamePattern(R"(Grp_Wheel(?:_Steering(?:_Rotating)?)?_(\d)_(\d))");
    std::smatch matches;
    if (!std::regex_match(node_name, matches, kWheelNamePattern)) {
        return WheelSlot::kNone;
    }
    const std::string axle = matches[1].str();
    const std::string index = matches[2].str();
    if (axle == "0") {
        if (index == "0") {
            return WheelSlot::kFrontRight;
        }
        if (index == "1") {
            return WheelSlot::kFrontLeft;
        }
    }
    if (axle == "1") {
        if (index == "0") {
            return WheelSlot::kRearRight;
        }
        if (index == "1") {
            return WheelSlot::kRearLeft;
        }
    }
    return WheelSlot::kNone;
}

WheelNodeRole WheelNodeRoleFromName(const std::string& node_name) {
    if (!Contains(node_name, kWheelGroup)) {
        return WheelNodeRole::kNone;
    }
    if (Contains(node_name, "Steering_Rotating")) {
        return WheelNodeRole::kSteeringRotating;
    }
    if (Contains(node_name, "Steering")) {
        return WheelNodeRole::kSteering;
    }
    return WheelNodeRole::kWheel;
}

std::vector<WheelNode> FindWheelNodes(const tinygltf::Model& model) {
    std::vector<WheelNode> wheel_nodes;
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
        const std::string& name = model.nodes[i].name;
        // The cheap test first: environments can have many nodes, and few of them are wheels.
        const WheelNodeRole role = WheelNodeRoleFromName(name);
        if (role == WheelNodeRole::kNone) {
            continue;
        }
        const WheelSlot slot = ClassifyWheelSlotFromName(name);
        if (slot != WheelSlot::kNone) {
            wheel_nodes.push_back({static_cast<int>(i), role, slot});
        }
    }
    return wheel_nodes;
}

}  // namespace vecosim::assets
