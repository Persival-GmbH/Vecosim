// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/built_in_interfaces.h"

#include <stdexcept>

#include <gtest/gtest.h>

namespace vecosim::editor {
namespace {

TEST(BuiltInInterfacesTest, TheTraceWriterHasOneInputItsOutputFolderAndItsFormat) {
    const fmi::FmuInterface trace_writer = TraceWriterInterface();
    ASSERT_EQ(trace_writer.ports.size(), 1U);
    EXPECT_EQ(trace_writer.ports[0].name, "OSMPIn");
    EXPECT_EQ(trace_writer.ports[0].kind, fmi::OsmpPortKind::kInput);
    EXPECT_TRUE(trace_writer.ports[0].message_type.empty());
    ASSERT_EQ(trace_writer.parameters.size(), 2U);
    EXPECT_EQ(trace_writer.parameters[0].name, "output_folder");
    EXPECT_EQ(trace_writer.parameters[0].type, fmi::VariableType::kString);
    EXPECT_TRUE(trace_writer.parameters[0].looks_like_path);
    EXPECT_EQ(trace_writer.parameters[1].name, "format");
    EXPECT_EQ(trace_writer.parameters[1].type, fmi::VariableType::kString);
    EXPECT_FALSE(trace_writer.parameters[1].looks_like_path);
    EXPECT_TRUE(trace_writer.problems.empty());
    EXPECT_TRUE(trace_writer.has_binary_for_platform);
}

TEST(BuiltInInterfacesTest, TheVisualizerHasNumberedInputsAndNoParameters) {
    const fmi::FmuInterface visualizer = VisualizerInterface(3);
    ASSERT_EQ(visualizer.ports.size(), 3U);
    EXPECT_EQ(visualizer.ports[0].name, "OSMPIn[1]");
    EXPECT_EQ(visualizer.ports[2].name, "OSMPIn[3]");
    for (const fmi::OsmpPort& port : visualizer.ports) {
        EXPECT_EQ(port.kind, fmi::OsmpPortKind::kInput);
    }
    EXPECT_TRUE(visualizer.parameters.empty());
    EXPECT_TRUE(visualizer.problems.empty());
    EXPECT_TRUE(VisualizerInterface(0).ports.empty());
    EXPECT_EQ(VisualizerInputName(11), "OSMPIn[12]");
}

TEST(BuiltInInterfacesTest, SelectsTheInterfaceByKind) {
    EXPECT_EQ(BuiltInInterface(cosim::NodeKind::kTraceWriter).ports[0].name, "OSMPIn");
    EXPECT_EQ(BuiltInInterface(cosim::NodeKind::kVisualizer, 2).ports.size(), 2U);
    EXPECT_THROW(BuiltInInterface(cosim::NodeKind::kFmu), std::invalid_argument);
}

TEST(BuiltInInterfacesTest, AcceptsTheMessageTypesOfEachBuiltIn) {
    // the 3D view shows ground truth, sensor views and sensor data.
    for (const char* type : {"GroundTruth", "SensorView", "SensorData"}) {
        EXPECT_TRUE(AcceptsMessageType(cosim::NodeKind::kVisualizer, type)) << type;
        EXPECT_TRUE(AcceptsMessageType(cosim::NodeKind::kTraceWriter, type)) << type;
    }
    EXPECT_FALSE(AcceptsMessageType(cosim::NodeKind::kVisualizer, "TrafficUpdate"));
    EXPECT_TRUE(AcceptsMessageType(cosim::NodeKind::kTraceWriter, "TrafficUpdate"));
    for (const char* type : {"", "sensorview", "Camera"}) {
        EXPECT_FALSE(AcceptsMessageType(cosim::NodeKind::kVisualizer, type)) << type;
        EXPECT_FALSE(AcceptsMessageType(cosim::NodeKind::kTraceWriter, type)) << type;
    }
    EXPECT_FALSE(AcceptsMessageType(cosim::NodeKind::kFmu, "SensorView"));
}

}  // namespace
}  // namespace vecosim::editor
