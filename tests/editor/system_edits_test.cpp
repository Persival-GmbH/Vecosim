// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_edits.h"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "editor/built_in_interfaces.h"
#include "editor/system_checks.h"
#include "editor_test_support.h"
#include "osi/trace_file_name.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {
namespace {

using fmi::OsmpPortKind;
using testing::ElementsAre;
using testing::HasSubstr;

constexpr const char* kLidar = "/fmus/lidar.fmu";

InterfaceMap Interfaces() {
    InterfaceMap interfaces;
    interfaces["/fmus/esmini.fmu"] = test::Interface({test::Port("OSMPSensorViewOut", OsmpPortKind::kOutput, "SensorView")});
    interfaces[kLidar] =
        test::Interface({test::Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView"), test::Port("OSMPSensorDataOut", OsmpPortKind::kOutput, "SensorData")});
    return interfaces;
}

fmi::FmuInterface LidarInterface() {
    fmi::FmuInterface lidar = *Interfaces().at(kLidar);
    lidar.model_identifier = "Lidar";
    lidar.ports.push_back(test::Port("OSMPSensorViewInConfigRequest", OsmpPortKind::kConfigRequest, "SensorViewConfiguration"));
    return lidar;
}

std::vector<std::string> Names(const ssp::SsdDocument& document) {
    std::vector<std::string> names;
    names.reserve(document.components.size());
    for (const ssp::SsdComponent& component : document.components) {
        names.push_back(component.name);
    }
    return names;
}

std::vector<std::string> PortNames(const ssp::SsdComponent& component) {
    std::vector<std::string> names;
    names.reserve(component.ports.size());
    for (const ssp::SsdPort& port : component.ports) {
        names.push_back(port.name);
    }
    return names;
}

std::vector<std::string> Links(const ssp::SsdDocument& document) {
    std::vector<std::string> links;
    links.reserve(document.connections.size());
    for (const ssp::SsdConnection& connection : document.connections) {
        links.push_back(connection.from.node + "." + connection.from.port + "->" + connection.to.node + "." + connection.to.port);
    }
    return links;
}

const ssp::SsdComponent& Component(const ssp::SsdDocument& document, const std::string& name) {
    const ssp::SsdComponent* component = FindComponent(document, name);
    if (component == nullptr) {
        throw std::out_of_range(name);
    }
    return *component;
}

// The structural rules of ValidateDocument() hold: no Errors.
void ExpectValid(const ssp::SsdDocument& document) {
    for (const report::Report& problem : ssp::ValidateDocument(document, "test")) {
        EXPECT_NE(problem.severity, report::Severity::kError) << problem.message;
    }
}

TEST(SystemEditsTest, NamesComponentsUniquely) {
    const ssp::SsdDocument document = test::EsminiLidarView();
    EXPECT_EQ(UniqueComponentName(document, "Lidar"), "Lidar");
    EXPECT_EQ(UniqueComponentName(document, "lidar"), "lidar_2");
    EXPECT_EQ(UniqueComponentName(document, "a.b\tc"), "a_b_c");
    EXPECT_EQ(UniqueComponentName(document, ""), "Component");
    EXPECT_EQ(NameProblem(document, "lidar"), "The name \"lidar\" is used by another component.");
    EXPECT_FALSE(NameProblem(document, "lidar", "lidar"));
    EXPECT_TRUE(NameProblem(document, ""));
    EXPECT_TRUE(NameProblem(document, "a.b"));
}

TEST(SystemEditsTest, AddsAnFmuWithItsInputsAndOutputs) {
    const ssp::SsdDocument document = AddFmu(test::EsminiLidarView(), "/fmus/Lidar.fmu", LidarInterface(), CanvasPoint {10.0, 20.0}, CanvasSize {200.0, 100.0});
    const ssp::SsdComponent& added = document.components.back();
    EXPECT_EQ(added.name, "Lidar");
    EXPECT_EQ(added.kind, cosim::NodeKind::kFmu);
    EXPECT_EQ(added.source, "/fmus/Lidar.fmu");
    EXPECT_THAT(PortNames(added), ElementsAre("OSMPSensorViewIn", "OSMPSensorDataOut"));  // no configuration port
    EXPECT_EQ(added.ports[1].direction, ssp::PortDirection::kOutput);
    EXPECT_FALSE(added.step_size);  // the FMU's default
    EXPECT_TRUE(added.parameters.empty());
    ASSERT_TRUE(added.geometry);
    EXPECT_EQ(CanvasPosition(*added.geometry), (CanvasPoint {10.0, 20.0}));
    ExpectValid(document);

    const ssp::SsdDocument twice = AddFmu(document, "/fmus/Lidar.fmu", LidarInterface(), CanvasPoint {});
    EXPECT_EQ(twice.components.back().name, "Lidar_2");
    const fmi::FmuInterface anonymous;
    EXPECT_EQ(AddFmu(document, "/fmus/my.sensor.fmu", anonymous, CanvasPoint {}).components.back().name, "my_sensor");
}

TEST(SystemEditsTest, AddsBuiltInNodesAndRefusesASecondVisualizer) {
    ssp::SsdDocument document;
    document = AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {});
    EXPECT_EQ(document.components.back().name, "Visualizer");
    EXPECT_TRUE(document.components.back().ports.empty());  // inputs come with connections
    EXPECT_THROW(AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {}), EditError);
    EXPECT_THROW(AddBuiltIn(document, cosim::NodeKind::kFmu, CanvasPoint {}), EditError);
    document = AddBuiltIn(document, cosim::NodeKind::kTraceWriter, CanvasPoint {}, kDefaultNodeSize, "/systems/output");
    const ssp::SsdComponent& writer = document.components.back();
    EXPECT_EQ(writer.name, "TraceWriter");
    EXPECT_THAT(PortNames(writer), ElementsAre("OSMPIn"));
    ASSERT_EQ(writer.parameters.size(), 1U);
    EXPECT_EQ(writer.parameters[0].name, "output_folder");
    EXPECT_EQ(writer.parameters[0].value, "/systems/output");
    EXPECT_TRUE(writer.parameters[0].is_path);
    ExpectValid(document);
}

TEST(SystemEditsTest, RemovesAComponentWithItsConnections) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.ignored_connections.push_back(ssp::SsdIgnoredConnection {"lidar", "OSMPSensorViewInConfigRequest.base.lo", "esmini", "OSMPSensorViewInConfig.base.lo", {}});
    const ssp::SsdDocument edited = Remove(document, {"lidar"}, {});
    EXPECT_THAT(Names(edited), ElementsAre("esmini", "view"));
    // The visualizer input of the lidar is gone; esmini's stream moves to OSMPIn[1].
    EXPECT_THAT(Links(edited), ElementsAre("esmini.OSMPSensorViewOut->view.OSMPIn[1]"));
    EXPECT_THAT(PortNames(Component(edited, "view")), ElementsAre("OSMPIn[1]"));
    EXPECT_TRUE(edited.ignored_connections.empty());
    ExpectValid(edited);
    EXPECT_THROW(Remove(document, {"nobody"}, {}), EditError);
    EXPECT_THROW(Remove(document, {}, {7}), EditError);
}

TEST(SystemEditsTest, VisualizerInputsShrinkAndTheGroundTruthFollows) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[2].ground_truth_input = "OSMPIn[2]";  // esmini's stream
    // Removing the lidar's stream at OSMPIn[1] renumbers esmini's to OSMPIn[1], and the ground truth with it.
    const ssp::SsdDocument edited = Disconnect(document, 1);
    EXPECT_THAT(PortNames(Component(edited, "view")), ElementsAre("OSMPIn[1]"));
    EXPECT_EQ(Component(edited, "view").ground_truth_input, "OSMPIn[1]");
    EXPECT_THAT(Links(edited), ElementsAre("esmini.OSMPSensorViewOut->lidar.OSMPSensorViewIn", "esmini.OSMPSensorViewOut->view.OSMPIn[1]"));
    ExpectValid(edited);
    // Removing the ground-truth stream itself resets the choice to the default.
    const ssp::SsdDocument without = Disconnect(document, 2);
    EXPECT_FALSE(Component(without, "view").ground_truth_input);
    ExpectValid(without);
}

TEST(SystemEditsTest, VisualizerInputsGrowWithEveryStream) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document = Remove(document, {}, {1, 2});
    EXPECT_TRUE(Component(document, "view").ports.empty());
    document = ConnectToVisualizer(document, Interfaces(), cosim::PortRef {"lidar", "OSMPSensorDataOut"});
    document = ConnectToVisualizer(document, Interfaces(), cosim::PortRef {"esmini", "OSMPSensorViewOut"});
    EXPECT_THAT(PortNames(Component(document, "view")), ElementsAre("OSMPIn[1]", "OSMPIn[2]"));
    EXPECT_EQ(Links(document).back(), "esmini.OSMPSensorViewOut->view.OSMPIn[2]");
    EXPECT_EQ(FreeVisualizerInput(Component(document, "view")), "OSMPIn[3]");
    ExpectValid(document);
    EXPECT_THROW(ConnectToVisualizer(document, Interfaces(), cosim::PortRef {"esmini", "OSMPSensorViewOut"}), EditError);  // already shown
    EXPECT_THROW(ConnectToVisualizer(Remove(document, {"view"}, {}), Interfaces(), cosim::PortRef {"esmini", "OSMPSensorViewOut"}), EditError);
}

TEST(SystemEditsTest, ConnectingToAnOccupiedInputReplacesItsConnection) {
    // One undo step, at the same place.
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components.push_back(test::FmuComponent("source2", "/fmus/esmini.fmu", {test::Out("OSMPSensorViewOut")}));
    document.connections[0].parts[0].attributes.push_back(ssp::ForeignAttribute {"suppressUnitConversion", "false"});
    const ssp::SsdDocument edited = Connect(document, Interfaces(), cosim::PortRef {"source2", "OSMPSensorViewOut"}, cosim::PortRef {"lidar", "OSMPSensorViewIn"});
    ASSERT_EQ(edited.connections.size(), 3U);
    EXPECT_EQ(Links(edited)[0], "source2.OSMPSensorViewOut->lidar.OSMPSensorViewIn");
    EXPECT_TRUE(edited.connections[0].parts[0].attributes.empty());  // a new connection has no foreign content
    ExpectValid(edited);
    EXPECT_THROW(Connect(document, Interfaces(), cosim::PortRef {"lidar", "OSMPSensorDataOut"}, cosim::PortRef {"lidar", "OSMPSensorViewIn"}), EditError);
    try {
        Connect(document, Interfaces(), cosim::PortRef {"lidar", "OSMPSensorDataOut"}, cosim::PortRef {"source2", "OSMPSensorViewOut"});
        FAIL() << "connected to an output";
    } catch (const EditError& error) {
        EXPECT_THAT(error.what(), HasSubstr("is an output"));
        EXPECT_FALSE(error.Hint().empty());
    }
}

TEST(SystemEditsTest, RenamesAComponentInEveryConnection) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.ignored_connections.push_back(ssp::SsdIgnoredConnection {"lidar", "OSMPSensorViewInConfigRequest.base.lo", "esmini", "OSMPSensorViewInConfig.base.lo", {}});
    const ssp::SsdDocument edited = Rename(document, "esmini", "scenario");
    EXPECT_THAT(Names(edited), ElementsAre("scenario", "lidar", "view"));
    EXPECT_EQ(Links(edited)[0], "scenario.OSMPSensorViewOut->lidar.OSMPSensorViewIn");
    EXPECT_EQ(Links(edited)[2], "scenario.OSMPSensorViewOut->view.OSMPIn[2]");
    EXPECT_EQ(edited.ignored_connections[0].end_element, "scenario");
    ExpectValid(edited);
    EXPECT_THROW(Rename(document, "esmini", "lidar"), EditError);
    EXPECT_THROW(Rename(document, "esmini", ""), EditError);
    EXPECT_THROW(Rename(document, "esmini", "es.mini"), EditError);
    EXPECT_THROW(Rename(document, "nobody", "x"), EditError);
    EXPECT_TRUE(Rename(document, "esmini", "esmini") == document);
    EXPECT_EQ(SetSystemName(document, "renamed").name, "renamed");
    EXPECT_THROW(SetSystemName(document, ""), EditError);
}

TEST(SystemEditsTest, MovesComponentsAndKeepsTheTextOfUnmovedOnes) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[0].geometry = ssp::SsdGeometry {"-704.0", "-168.0", "-401.0", "51.0", {ssp::ForeignAttribute {"iconFixedAspectRatio", "true"}}};
    const CanvasPoint unmoved = *CanvasPosition(*document.components[0].geometry);
    const ssp::SsdDocument edited = Move(document, {{"esmini", unmoved}, {"lidar", CanvasPoint {100.0, 50.0}}}, {{"lidar", CanvasSize {300.0, 120.0}}});
    EXPECT_TRUE(edited.components[0].geometry == document.components[0].geometry);
    ASSERT_TRUE(edited.components[1].geometry);
    EXPECT_EQ(*CanvasPosition(*edited.components[1].geometry), (CanvasPoint {100.0, 50.0}));
    EXPECT_EQ(edited.components[1].geometry->x2, "400");

    const ssp::SsdDocument moved = Move(document, {{"esmini", CanvasPoint {0.0, 0.0}}}, {});
    EXPECT_THAT(moved.components[0].geometry->attributes, ElementsAre(ssp::ForeignAttribute {"iconFixedAspectRatio", "true"}));
    EXPECT_THROW(Move(document, {{"nobody", CanvasPoint {}}}, {}), EditError);
}

TEST(SystemEditsTest, SetsAndResetsParameters) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document = SetParameter(document, "lidar", "range", ssp::ParameterType::kReal, "120.5");
    document = SetParameter(document, "lidar", "scenario", ssp::ParameterType::kString, "/data/a.xosc");
    document = SetPathParameter(document, "lidar", "scenario", true);
    const auto& parameters = Component(document, "lidar").parameters;
    ASSERT_EQ(parameters.size(), 2U);
    EXPECT_EQ(parameters[0].value, "120.5");
    EXPECT_TRUE(parameters[1].is_path);
    ExpectValid(document);

    // Changing the value keeps the place and the path mark; another type drops the mark.
    ssp::SsdDocument changed = SetParameter(document, "lidar", "scenario", ssp::ParameterType::kString, "/data/b.xosc");
    EXPECT_TRUE(Component(changed, "lidar").parameters[1].is_path);
    changed = SetParameter(changed, "lidar", "scenario", ssp::ParameterType::kInteger, "3");
    EXPECT_FALSE(Component(changed, "lidar").parameters[1].is_path);

    EXPECT_THROW(SetParameter(document, "lidar", "range", ssp::ParameterType::kReal, "far"), EditError);
    EXPECT_THROW(SetParameter(document, "lidar", "count", ssp::ParameterType::kInteger, "1.5"), EditError);
    EXPECT_THROW(SetParameter(document, "lidar", "on", ssp::ParameterType::kBoolean, "yes"), EditError);
    EXPECT_THROW(SetPathParameter(document, "lidar", "range", true), EditError);
    EXPECT_THROW(SetPathParameter(document, "lidar", "missing", true), EditError);

    const ssp::SsdDocument reset = ResetParameter(document, "lidar", "range");
    ASSERT_EQ(Component(reset, "lidar").parameters.size(), 1U);
    EXPECT_TRUE(ResetParameter(reset, "lidar", "range") == reset);
}

TEST(SystemEditsTest, SetsTheStepSizeAsDecimalOrFraction) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[1].foreign.annotations.push_back(ssp::ForeignElement {
        "Annotation",
        R"(<ssc:Annotation type="com.avl.model.connect.ssp.component" xmlns:mc="com.avl.model.connect.ssp.component"><mc:Component deltaTime="0.1"/></ssc:Annotation>)"});
    document = SetStepSize(document, "lidar", "1/30");
    EXPECT_EQ(Component(document, "lidar").step_size, "1/30");
    // OpenMCx's step size follows, as a decimal.
    EXPECT_THAT(Component(document, "lidar").foreign.annotations[0].xml, HasSubstr(R"(deltaTime="0.03333333333333333")"));
    const ssp::SsdDocument decimal = SetStepSize(document, "lidar", "0.05");
    EXPECT_EQ(Component(decimal, "lidar").step_size, "0.05");
    EXPECT_THAT(Component(decimal, "lidar").foreign.annotations[0].xml, HasSubstr(R"(deltaTime="0.05")"));
    EXPECT_FALSE(Component(SetStepSize(document, "lidar", ""), "lidar").step_size);
    for (const char* invalid : {"0", "-1", "abc"}) {
        EXPECT_THROW(SetStepSize(document, "lidar", invalid), EditError) << invalid;
    }
    EXPECT_THROW(SetStepSize(document, "view", "0.1"), EditError);
}

TEST(SystemEditsTest, ChoosesTheGroundTruthInput) {
    const ssp::SsdDocument document = SetGroundTruthInput(test::EsminiLidarView(), "view", "OSMPIn[2]");
    EXPECT_EQ(Component(document, "view").ground_truth_input, "OSMPIn[2]");
    EXPECT_FALSE(Component(SetGroundTruthInput(document, "view", std::nullopt), "view").ground_truth_input);
    EXPECT_THROW(SetGroundTruthInput(document, "view", "OSMPIn[3]"), EditError);
    EXPECT_THROW(SetGroundTruthInput(document, "lidar", "OSMPIn[1]"), EditError);
}

TEST(SystemEditsTest, ExcludesAnFmuFromParallelExecution) {
    const ssp::SsdDocument document = SetExcludedFromParallelExecution(test::EsminiLidarView(), "lidar", true);
    EXPECT_TRUE(Component(document, "lidar").exclude_from_parallel);
    EXPECT_FALSE(Component(document, "esmini").exclude_from_parallel);
    EXPECT_FALSE(Component(SetExcludedFromParallelExecution(document, "lidar", false), "lidar").exclude_from_parallel);
    EXPECT_THROW(SetExcludedFromParallelExecution(document, "view", true), EditError);
    EXPECT_THROW(SetExcludedFromParallelExecution(document, "unknown", true), EditError);
}

TEST(SystemEditsTest, SetsTheExperimentAndOpenMcxsEndType) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.experiment.foreign.annotations.push_back(
        ssp::ForeignElement {"Annotation", R"(<ssc:Annotation type="com.avl.model.connect.ssp.task" xmlns:mc="m"><mc:Task deltaTime="0.1" endType="end_time"/></ssc:Annotation>)"});
    ssp::SsdExperiment settings;
    settings.start_time = "0";
    settings.stop_time = "20";
    settings.end_type = cosim::EndType::kFirstComponent;
    settings.pacing = cosim::PacingMode::kRealTimeLimited;
    settings.execution = cosim::ExecutionMode::kParallel;
    const ssp::SsdDocument edited = SetExperiment(document, settings);
    EXPECT_EQ(edited.experiment.stop_time, "20");
    EXPECT_EQ(edited.experiment.end_type, cosim::EndType::kFirstComponent);
    EXPECT_EQ(edited.experiment.pacing, cosim::PacingMode::kRealTimeLimited);
    EXPECT_EQ(edited.experiment.execution, cosim::ExecutionMode::kParallel);
    EXPECT_THAT(edited.experiment.foreign.annotations[0].xml, HasSubstr(R"(endType="first_component")"));
    settings.stop_time = "0";
    EXPECT_THROW(SetExperiment(document, settings), EditError);
    settings.stop_time = "soon";
    EXPECT_THROW(SetExperiment(document, settings), EditError);
    settings.stop_time.reset();  // run until stopped
    EXPECT_FALSE(SetExperiment(document, settings).experiment.stop_time);
}

TEST(SystemEditsTest, RecordsAnOutputWithANewTraceWriter) {
    const ssp::SsdDocument document =
        RecordOutput(test::EsminiLidarView(), Interfaces(), cosim::PortRef {"lidar", "OSMPSensorDataOut"}, CanvasPoint {400.0, 0.0}, kDefaultNodeSize, "/systems/output");
    const ssp::SsdComponent& writer = document.components.back();
    EXPECT_EQ(writer.name, "Record_lidar");
    EXPECT_EQ(writer.kind, cosim::NodeKind::kTraceWriter);
    EXPECT_EQ(Links(document).back(), "lidar.OSMPSensorDataOut->Record_lidar.OSMPIn");
    ExpectValid(document);
    EXPECT_THROW(RecordOutput(test::EsminiLidarView(), Interfaces(), cosim::PortRef {"lidar", "OSMPSensorViewIn"}, CanvasPoint {}), EditError);
}

TEST(SystemEditsTest, ComparesAndReloadsAChangedInterface) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[1].ports.push_back(test::In("OSMPSensorViewInConfigRequest"));
    document.components[1].ports[0].connectors[0].elements.push_back(ssp::ForeignElement {"ConnectorGeometry", R"(<ssd:ConnectorGeometry x="0" y="0.5"/>)"});
    // The new lidar FMU outputs SensorData under another name and gets a second input.
    fmi::FmuInterface changed;
    changed.ports = {test::Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView"), test::Port("OSMPTrafficUpdateIn", OsmpPortKind::kInput, "TrafficUpdate"),
                     test::Port("OSMPSensorDataOut2", OsmpPortKind::kOutput, "SensorData"),
                     test::Port("OSMPSensorViewInConfigRequest", OsmpPortKind::kConfigRequest, "SensorViewConfiguration")};

    const InterfaceDiff diff = CompareInterface(document, "lidar", changed);
    EXPECT_TRUE(diff.Changed());
    ASSERT_EQ(diff.added.size(), 2U);
    EXPECT_EQ(diff.added[0].name, "OSMPTrafficUpdateIn");
    EXPECT_THAT(diff.removed, ElementsAre("OSMPSensorDataOut"));
    EXPECT_THAT(diff.dropped_connections, ElementsAre(1U));
    EXPECT_FALSE(CompareInterface(document, "lidar", LidarInterface()).Changed());

    const ssp::SsdDocument reloaded = ReloadInterface(document, "lidar", changed);
    const ssp::SsdComponent& lidar = Component(reloaded, "lidar");
    EXPECT_THAT(PortNames(lidar), ElementsAre("OSMPSensorViewIn", "OSMPSensorViewInConfigRequest", "OSMPTrafficUpdateIn", "OSMPSensorDataOut2"));
    EXPECT_EQ(lidar.ports[0].connectors[0].elements.size(), 1U);  // kept with its port
    EXPECT_THAT(Links(reloaded), ElementsAre("esmini.OSMPSensorViewOut->lidar.OSMPSensorViewIn", "esmini.OSMPSensorViewOut->view.OSMPIn[1]"));
    ExpectValid(reloaded);
    EXPECT_THROW(ReloadInterface(document, "view", changed), EditError);
}

TEST(SystemEditsTest, EveryEditKeepsAValidSystemValid) {
    // A sequence of edits from an empty system, checked after each step.
    const InterfaceMap interfaces = Interfaces();
    const std::vector<std::function<ssp::SsdDocument(const ssp::SsdDocument&)>> edits {
        [](const auto& document) { return AddFmu(document, "/fmus/esmini.fmu", *Interfaces().at("/fmus/esmini.fmu"), CanvasPoint {}); },
        [](const auto& document) { return AddFmu(document, kLidar, LidarInterface(), CanvasPoint {300.0, 0.0}); },
        [](const auto& document) { return AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {600.0, 0.0}); },
        [&](const auto& document) { return Connect(document, interfaces, cosim::PortRef {"esmini", "OSMPSensorViewOut"}, cosim::PortRef {"Lidar", "OSMPSensorViewIn"}); },
        [&](const auto& document) { return ConnectToVisualizer(document, interfaces, cosim::PortRef {"Lidar", "OSMPSensorDataOut"}); },
        [&](const auto& document) { return ConnectToVisualizer(document, interfaces, cosim::PortRef {"esmini", "OSMPSensorViewOut"}); },
        [](const auto& document) { return SetGroundTruthInput(document, "Visualizer", "OSMPIn[2]"); },
        [](const auto& document) { return Rename(document, "esmini", "scenario"); },
        [](const auto& document) { return SetStepSize(document, "Lidar", "0.1"); },
        [](const auto& document) { return SetParameter(document, "Lidar", "range", ssp::ParameterType::kReal, "100"); },
        [&](const auto& document) { return RecordOutput(document, interfaces, cosim::PortRef {"Lidar", "OSMPSensorDataOut"}, CanvasPoint {600.0, 300.0}); },
        [](const auto& document) { return Move(document, {{"Lidar", CanvasPoint {320.0, 40.0}}}, {}); },
        [](const auto& document) { return Disconnect(document, 1); },
        [](const auto& document) { return Remove(document, {"scenario"}, {}); },
    };
    ssp::SsdDocument document;
    for (std::size_t step = 0; step < edits.size(); ++step) {
        SCOPED_TRACE("edit " + std::to_string(step));
        const ssp::SsdDocument before = document;
        document = edits[step](document);
        EXPECT_FALSE(document == before);
        ExpectValid(document);
    }
    EXPECT_THAT(Names(document), ElementsAre("Lidar", "Visualizer", "Record_Lidar"));
    EXPECT_TRUE(Component(document, "Visualizer").ports.empty());
    EXPECT_FALSE(Component(document, "Visualizer").ground_truth_input);
}

TEST(SystemEditsTest, TheFreeVisualizerInputIsTheNextUnusedNumber) {
    // A hand-written visualizer may number its inputs with gaps; the new stream never takes an existing input.
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[2].ports[0].name = "OSMPIn[3]";
    document.connections[1].to.port = "OSMPIn[3]";
    EXPECT_EQ(FreeVisualizerInput(document.components[2]), "OSMPIn[4]");
    document = Disconnect(document, 0);  // normalizes the visualizer: OSMPIn[3] -> OSMPIn[1], OSMPIn[2] stays
    EXPECT_THAT(PortNames(Component(document, "view")), ElementsAre("OSMPIn[1]", "OSMPIn[2]"));
    ExpectValid(document);
}

TEST(SystemEditsTest, AMovedNodeWithoutKnownSizeKeepsItsSize) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[0].geometry = SspGeometry(CanvasPoint {0.0, 0.0}, CanvasSize {300.0, 150.0});
    const ssp::SsdDocument moved = Move(document, {{"esmini", CanvasPoint {50.0, 50.0}}}, {});
    EXPECT_TRUE(moved.components[0].geometry == SspGeometry(CanvasPoint {50.0, 50.0}, CanvasSize {300.0, 150.0}));
}

TEST(SystemEditsTest, OpenMcxsEndTypeFollowsTheDefaultEndType) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.experiment.foreign.annotations.push_back(
        ssp::ForeignElement {"Annotation", R"(<ssc:Annotation type="com.avl.model.connect.ssp.task" xmlns:mc="m"><mc:Task endType="end_time"/></ssc:Annotation>)"});
    const ssp::SsdDocument edited = SetExperiment(document, ssp::SsdExperiment {});
    EXPECT_THAT(edited.experiment.foreign.annotations[0].xml, HasSubstr(R"(endType="first_component")"));
}

TEST(SystemEditsTest, RecordsEveryVisualizedStreamOnce) {
    // "Record all visualized streams" adds one trace writer per visualizer input.
    const ssp::SsdDocument document = RecordVisualizedStreams(test::EsminiLidarView(), Interfaces(), "view", CanvasPoint {800.0, 0.0}, kDefaultNodeSize, "/systems/output");
    ASSERT_EQ(document.components.size(), 5U);
    EXPECT_EQ(document.components[3].name, "Record_lidar");
    EXPECT_EQ(document.components[4].name, "Record_esmini");
    EXPECT_THAT(Links(document), testing::Contains("lidar.OSMPSensorDataOut->Record_lidar.OSMPIn"));
    EXPECT_THAT(Links(document), testing::Contains("esmini.OSMPSensorViewOut->Record_esmini.OSMPIn"));
    // Placed below each other.
    ASSERT_TRUE(document.components[3].geometry && document.components[4].geometry);
    EXPECT_LT(CanvasPosition(*document.components[3].geometry)->y, CanvasPosition(*document.components[4].geometry)->y);
    ExpectValid(document);

    // Streams recorded already get no second trace writer.
    const ssp::SsdDocument again = RecordVisualizedStreams(document, Interfaces(), "view", CanvasPoint {});
    EXPECT_EQ(again.components.size(), document.components.size());
    EXPECT_THROW(RecordVisualizedStreams(document, Interfaces(), "lidar", CanvasPoint {}), EditError);
}

TEST(SystemEditsTest, SetsTheOutputFolderOfATraceWriterAsAPath) {
    ssp::SsdDocument document = AddBuiltIn(test::EsminiLidarView(), cosim::NodeKind::kTraceWriter, CanvasPoint {});
    EXPECT_TRUE(Component(document, "TraceWriter").parameters.empty());
    document = SetOutputFolder(document, "TraceWriter", "/data/traces");
    const auto& parameters = Component(document, "TraceWriter").parameters;
    ASSERT_EQ(parameters.size(), 1U);
    EXPECT_EQ(parameters[0].name, "output_folder");
    EXPECT_EQ(parameters[0].value, "/data/traces");
    EXPECT_TRUE(parameters[0].is_path);
    EXPECT_TRUE(Component(SetOutputFolder(document, "TraceWriter", ""), "TraceWriter").parameters.empty());
    EXPECT_THROW(SetOutputFolder(document, "lidar", "/data"), EditError);
}

TEST(SystemEditsTest, SetsTheFormatOfATraceWriter) {
    ssp::SsdDocument document = AddBuiltIn(test::EsminiLidarView(), cosim::NodeKind::kTraceWriter, CanvasPoint {});
    EXPECT_EQ(TraceWriterFormat(Component(document, "TraceWriter")), osi::TraceFileFormat::kBinary);

    document = SetTraceFormat(document, "TraceWriter", osi::TraceFileFormat::kMcap);
    const auto& parameters = Component(document, "TraceWriter").parameters;
    ASSERT_EQ(parameters.size(), 1U);
    EXPECT_EQ(parameters[0].name, "format");
    EXPECT_EQ(parameters[0].value, "mcap");
    EXPECT_FALSE(parameters[0].is_path);
    EXPECT_EQ(TraceWriterFormat(Component(document, "TraceWriter")), osi::TraceFileFormat::kMcap);

    // The binary format is the default and is not written.
    EXPECT_TRUE(Component(SetTraceFormat(document, "TraceWriter", osi::TraceFileFormat::kBinary), "TraceWriter").parameters.empty());
    EXPECT_THROW(SetTraceFormat(document, "lidar", osi::TraceFileFormat::kMcap), EditError);
}

TEST(SystemEditsTest, FillsOnlyMissingOutputFolders) {
    // the default folder of a saved system is its folder's "output".
    EXPECT_EQ(DefaultOutputFolder("/systems/lidar.ssd"), "/systems/output");
    ssp::SsdDocument document = AddBuiltIn(test::EsminiLidarView(), cosim::NodeKind::kTraceWriter, CanvasPoint {});
    document = AddBuiltIn(document, cosim::NodeKind::kTraceWriter, CanvasPoint {}, kDefaultNodeSize, "/data/traces");
    const std::string kept = document.components.back().name;

    const ssp::SsdDocument filled = FillMissingOutputFolders(document, "/systems/output");

    const auto& parameters = Component(filled, "TraceWriter").parameters;
    ASSERT_EQ(parameters.size(), 1U);
    EXPECT_EQ(parameters[0].value, "/systems/output");
    EXPECT_TRUE(parameters[0].is_path);
    EXPECT_EQ(Component(filled, kept), Component(document, kept));
    EXPECT_EQ(Component(filled, "lidar"), Component(document, "lidar"));
    EXPECT_TRUE(FillMissingOutputFolders(filled, "/other/output") == filled);
    EXPECT_TRUE(FillMissingOutputFolders(document, "") == document);
}

TEST(SystemEditsTest, LocatesAnFmuWithoutChangingItsPorts) {
    const ssp::SsdDocument document = SetFmuSource(test::EsminiLidarView(), "lidar", "/moved/lidar.fmu");
    EXPECT_EQ(Component(document, "lidar").source, "/moved/lidar.fmu");
    EXPECT_EQ(Component(document, "lidar").ports, test::EsminiLidarView().components[1].ports);
    EXPECT_EQ(Links(document), Links(test::EsminiLidarView()));
    EXPECT_THROW(SetFmuSource(document, "view", "/a.fmu"), EditError);
    EXPECT_THROW(SetFmuSource(document, "lidar", ""), EditError);
}

TEST(SystemEditsTest, ComparesAnInterfaceWithOnlyAddedOrOnlyRemovedPorts) {
    const ssp::SsdDocument document = test::EsminiLidarView();
    fmi::FmuInterface more = LidarInterface();
    more.ports.push_back(test::Port("OSMPGroundTruthOut", OsmpPortKind::kOutput, "GroundTruth"));
    const InterfaceDiff added = CompareInterface(document, "lidar", more);
    ASSERT_EQ(added.added.size(), 1U);
    EXPECT_EQ(added.added[0].name, "OSMPGroundTruthOut");
    EXPECT_EQ(added.added[0].direction, ssp::PortDirection::kOutput);
    EXPECT_TRUE(added.removed.empty());
    EXPECT_TRUE(added.dropped_connections.empty());

    fmi::FmuInterface fewer;
    fewer.ports = {test::Port("OSMPSensorDataOut", OsmpPortKind::kOutput, "SensorData")};
    const InterfaceDiff removed = CompareInterface(document, "lidar", fewer);
    EXPECT_TRUE(removed.added.empty());
    EXPECT_THAT(removed.removed, ElementsAre("OSMPSensorViewIn"));
    EXPECT_THAT(removed.dropped_connections, ElementsAre(0U));
    EXPECT_THROW(CompareInterface(document, "nobody", fewer), EditError);
}

TEST(SystemEditsTest, RefusesControlCharactersInValues) { EXPECT_THROW(SetParameter(test::EsminiLidarView(), "lidar", "label", ssp::ParameterType::kString, "a\x01b"), EditError); }

}  // namespace
}  // namespace vecosim::editor
