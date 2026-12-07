// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_view.h"

#include <gtest/gtest.h>

#include "editor/editor_test_support.h"

namespace vecosim::editor {
namespace {

using fmi::OsmpPortKind;
using test::Port;

InterfaceMap Interfaces() {
    return {{"/fmus/esmini.fmu", test::Interface({Port("OSMPSensorViewOut", OsmpPortKind::kOutput, "SensorView")})},
            {"/fmus/lidar.fmu", test::Interface({Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView"), Port("OSMPSensorDataOut", OsmpPortKind::kOutput, "SensorData"),
                                                 Port("OSMPSensorViewInConfig", OsmpPortKind::kInput, "SensorViewConfiguration")})}};
}

TEST(SystemViewTest, KindNames) {
    EXPECT_EQ(KindName(cosim::NodeKind::kFmu), "FMU");
    EXPECT_EQ(KindName(cosim::NodeKind::kVisualizer), "Visualizer");
    EXPECT_EQ(KindName(cosim::NodeKind::kTraceWriter), "Trace writer");
}

TEST(SystemViewTest, OneRowPerLogicalPortWithItsMessageType) {
    const ssp::SsdDocument document = test::EsminiLidarView();

    const auto rows = PortViews(document, document.components[1], Interfaces());

    ASSERT_EQ(rows.size(), 2U);
    EXPECT_EQ(rows[0].name, "OSMPSensorViewIn");
    EXPECT_EQ(rows[0].direction, ssp::PortDirection::kInput);
    EXPECT_EQ(rows[0].message_type, "SensorView");
    EXPECT_TRUE(rows[0].connected);
    EXPECT_EQ(rows[1].name, "OSMPSensorDataOut");
    EXPECT_EQ(rows[1].direction, ssp::PortDirection::kOutput);
    EXPECT_EQ(rows[1].message_type, "SensorData");
    EXPECT_FALSE(rows[1].ground_truth);
}

TEST(SystemViewTest, WithoutInterfaceTheTypeIsUnknown) {
    const ssp::SsdDocument document = test::EsminiLidarView();

    const auto rows = PortViews(document, document.components[1], {});

    ASSERT_EQ(rows.size(), 2U);
    EXPECT_TRUE(rows[0].message_type.empty());
}

TEST(SystemViewTest, BuiltInInputsShowTheTypeOfTheirProducer) {
    const ssp::SsdDocument document = test::EsminiLidarView();

    EXPECT_EQ(PortMessageType(document, Interfaces(), cosim::PortRef {"view", "OSMPIn[1]"}), "SensorData");
    EXPECT_EQ(PortMessageType(document, Interfaces(), cosim::PortRef {"view", "OSMPIn[2]"}), "SensorView");
    EXPECT_EQ(PortMessageType(document, Interfaces(), cosim::PortRef {"view", "OSMPIn[9]"}), "");
    EXPECT_EQ(PortMessageType(document, Interfaces(), cosim::PortRef {"nobody", "OSMPIn[1]"}), "");
}

TEST(SystemViewTest, TheGroundTruthInputDefaultsToTheFirstSensorView) {
    const ssp::SsdDocument document = test::EsminiLidarView();

    EXPECT_EQ(GroundTruthInput(document, document.components[2], Interfaces()), std::optional<std::string>("OSMPIn[2]"));
    // Without the interfaces, the types are unknown, so the first connected input is used.
    EXPECT_EQ(GroundTruthInput(document, document.components[2], {}), std::optional<std::string>("OSMPIn[1]"));
    const auto rows = PortViews(document, document.components[2], Interfaces());
    ASSERT_EQ(rows.size(), 2U);
    EXPECT_FALSE(rows[0].ground_truth);
    EXPECT_TRUE(rows[1].ground_truth);
}

TEST(SystemViewTest, TheConfiguredGroundTruthInputWinsIfConnected) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[2].ground_truth_input = "OSMPIn[1]";
    EXPECT_EQ(GroundTruthInput(document, document.components[2], Interfaces()), std::optional<std::string>("OSMPIn[1]"));

    document.components[2].ground_truth_input = "OSMPIn[3]";
    EXPECT_EQ(GroundTruthInput(document, document.components[2], Interfaces()), std::optional<std::string>("OSMPIn[2]"));

    document.connections.clear();
    EXPECT_FALSE(GroundTruthInput(document, document.components[2], Interfaces()).has_value());
}

TEST(SystemViewTest, RateTextShowsStepSizeAndRate) {
    ssp::SsdComponent component = test::FmuComponent("lidar", "/fmus/lidar.fmu", {});
    auto fmu_interface = std::make_shared<fmi::FmuInterface>();
    EXPECT_EQ(RateText(component, nullptr), "default step size");
    EXPECT_EQ(RateText(component, fmu_interface.get()), "default step size");

    fmu_interface->default_step_size = "0.05";
    EXPECT_EQ(RateText(component, fmu_interface.get()), "default 0.05 s (20 Hz)");

    component.step_size = "1/30";
    EXPECT_EQ(RateText(component, fmu_interface.get()), "1/30 s (30 Hz)");
    component.step_size = "0.1";
    EXPECT_EQ(RateText(component, nullptr), "0.1 s (10 Hz)");
    component.step_size = "abc";
    EXPECT_EQ(RateText(component, nullptr), "abc s");

    EXPECT_EQ(RateText(test::BuiltIn("view", cosim::NodeKind::kVisualizer, {}), nullptr), "event-driven");
}

TEST(SystemViewTest, FindsComponentsAndInterfaces) {
    const ssp::SsdDocument document = test::EsminiLidarView();
    const InterfaceMap interfaces = Interfaces();

    ASSERT_NE(FindComponent(document, "lidar"), nullptr);
    EXPECT_EQ(FindComponent(document, "missing"), nullptr);
    EXPECT_EQ(InterfaceOf(document.components[1], interfaces), interfaces.at("/fmus/lidar.fmu").get());
    EXPECT_EQ(InterfaceOf(document.components[2], interfaces), nullptr);
}

}  // namespace
}  // namespace vecosim::editor
