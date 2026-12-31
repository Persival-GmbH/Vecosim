// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_checks.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "editor/system_edits.h"
#include "editor_test_support.h"

namespace vecosim::editor {
namespace {

using fmi::OsmpPortKind;
using report::Severity;
using testing::HasSubstr;

constexpr const char* kEsmini = "/fmus/esmini.fmu";
constexpr const char* kLidar = "/fmus/lidar.fmu";

/// esmini (SensorView out) -> lidar (SensorView in, SensorData out) -> view, with esmini on the view, plus a camera
/// (SensorData in, TrafficCommand out), a generic writer (input without type) and a trace writer.
struct Fixture {
    ssp::SsdDocument document = test::EsminiLidarView();
    InterfaceMap interfaces;

    Fixture() {
        document.components.push_back(test::FmuComponent("camera", "/fmus/camera.fmu", {test::In("OSMPSensorDataIn"), test::Out("OSMPTrafficCommandOut")}));
        document.components.push_back(test::FmuComponent("generic", "/fmus/generic.fmu", {test::In("OSIIn"), test::Out("OSIOut")}));
        document.components.push_back(test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")}));
        document.components.back().parameters.push_back(ssp::SsdParameter {"output_folder", ssp::ParameterType::kString, "/out", true, {}});
        interfaces[kEsmini] = test::Interface({test::Port("OSMPSensorViewOut", OsmpPortKind::kOutput, "SensorView")});
        interfaces[kLidar] =
            test::Interface({test::Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView"), test::Port("OSMPSensorDataOut", OsmpPortKind::kOutput, "SensorData")});
        interfaces["/fmus/camera.fmu"] =
            test::Interface({test::Port("OSMPSensorDataIn", OsmpPortKind::kInput, "SensorData"), test::Port("OSMPTrafficCommandOut", OsmpPortKind::kOutput, "TrafficCommand")});
        interfaces["/fmus/generic.fmu"] = test::Interface({test::Port("OSIIn", OsmpPortKind::kInput, ""), test::Port("OSIOut", OsmpPortKind::kOutput, "")});
    }

    [[nodiscard]] ConnectCheck Check(const std::string& from, const std::string& from_port, const std::string& to, const std::string& to_port) const {
        return CanConnect(document, interfaces, cosim::PortRef {from, from_port}, cosim::PortRef {to, to_port});
    }
};

std::vector<ssp::ValidationIssue> Issues(const std::vector<ssp::ValidationIssue>& issues, const Severity severity) {
    std::vector<ssp::ValidationIssue> found;
    std::copy_if(issues.begin(), issues.end(), std::back_inserter(found), [severity](const ssp::ValidationIssue& issue) { return issue.report.severity == severity; });
    return found;
}

TEST(CanConnectTest, ConnectsAnOutputToAnInputOfTheSameType) {
    const Fixture fixture;
    const ConnectCheck check = fixture.Check("lidar", "OSMPSensorDataOut", "camera", "OSMPSensorDataIn");
    EXPECT_TRUE(check.allowed) << check.reason;
    EXPECT_TRUE(check.reason.empty());
    EXPECT_FALSE(check.replaces);
}

TEST(CanConnectTest, AConnectionGoesFromAnOutputToAnInput) {
    const Fixture fixture;
    EXPECT_THAT(fixture.Check("lidar", "OSMPSensorViewIn", "camera", "OSMPSensorDataIn").reason, HasSubstr("is an input"));
    EXPECT_THAT(fixture.Check("lidar", "OSMPSensorDataOut", "camera", "OSMPTrafficCommandOut").reason, HasSubstr("is an output"));
    EXPECT_THAT(fixture.Check("lidar", "Missing", "camera", "OSMPSensorDataIn").reason, HasSubstr("does not exist"));
    EXPECT_THAT(fixture.Check("nobody", "Out", "camera", "OSMPSensorDataIn").reason, HasSubstr("\"nobody\" does not exist"));
}

TEST(CanConnectTest, RefusesAnInputOfAnotherMessageType) {
    const Fixture fixture;
    const ConnectCheck check = fixture.Check("esmini", "OSMPSensorViewOut", "camera", "OSMPSensorDataIn");
    EXPECT_FALSE(check.allowed);
    EXPECT_EQ(check.reason, "SensorView cannot feed a SensorData input.");
}

TEST(CanConnectTest, AnEmptyTypeFitsEveryFmuInput) {
    // Generic FMUs such as trace file writers declare no message type.
    const Fixture fixture;
    EXPECT_TRUE(fixture.Check("esmini", "OSMPSensorViewOut", "generic", "OSIIn").allowed);
    EXPECT_TRUE(fixture.Check("generic", "OSIOut", "camera", "OSMPSensorDataIn").allowed);
}

TEST(CanConnectTest, TheVisualizerShowsGroundTruthSensorViewAndSensorDataOnly) {
    const Fixture fixture;
    EXPECT_THAT(fixture.Check("lidar", "OSMPSensorDataOut", "view", "OSMPIn[3]").reason, HasSubstr("already shown"));
    const ConnectCheck traffic = fixture.Check("camera", "OSMPTrafficCommandOut", "view", "OSMPIn[3]");
    EXPECT_FALSE(traffic.allowed);
    EXPECT_THAT(traffic.reason, HasSubstr("TrafficCommand"));
    EXPECT_THAT(traffic.reason, HasSubstr("SensorData only"));
    EXPECT_THAT(fixture.Check("generic", "OSIOut", "view", "OSMPIn[3]").reason, HasSubstr("declares no OSI message type"));
}

TEST(CanConnectTest, TheVisualizersFreeInputIsAdded) {
    Fixture fixture;
    fixture.document.connections.pop_back();  // esmini -> view OSMPIn[2]
    fixture.document.components[2].ports.pop_back();
    const ConnectCheck check = fixture.Check("esmini", "OSMPSensorViewOut", "view", "OSMPIn[2]");
    EXPECT_TRUE(check.allowed) << check.reason;
    EXPECT_TRUE(check.adds_visualizer_input);
    EXPECT_EQ(FreeVisualizerInput(fixture.document.components[2]), "OSMPIn[2]");
    // Only the next input is free, not any number.
    EXPECT_FALSE(fixture.Check("esmini", "OSMPSensorViewOut", "view", "OSMPIn[5]").allowed);
}

TEST(CanConnectTest, TheTraceWriterNeedsAKnownMessageType) {
    // the trace file name carries the message type.
    const Fixture fixture;
    EXPECT_TRUE(fixture.Check("camera", "OSMPTrafficCommandOut", "writer", "OSMPIn").allowed);
    EXPECT_THAT(fixture.Check("generic", "OSIOut", "writer", "OSMPIn").reason, HasSubstr("trace writer"));
}

TEST(CanConnectTest, AnOccupiedInputIsReplaced) {
    // one producer per input; the new connection replaces the old one.
    const Fixture fixture;
    const ConnectCheck check = fixture.Check("generic", "OSIOut", "lidar", "OSMPSensorViewIn");
    EXPECT_TRUE(check.allowed) << check.reason;
    EXPECT_EQ(check.replaces, std::optional<std::size_t>(0));
}

TEST(CanConnectTest, CyclesAreAllowedAndSelfConnectionsRefused) {
    // a cycle runs with a one-step delay.
    Fixture fixture;
    fixture.document.components.push_back(test::FmuComponent("a", "/fmus/generic.fmu", {test::In("OSIIn"), test::Out("OSIOut")}));
    fixture.document.connections.emplace_back(test::Link("generic", "OSIOut", "a", "OSIIn"));
    EXPECT_TRUE(fixture.Check("a", "OSIOut", "generic", "OSIIn").allowed);
    EXPECT_THAT(fixture.Check("generic", "OSIOut", "generic", "OSIIn").reason, HasSubstr("itself"));
}

TEST(CanConnectTest, RefusesAnExistingConnection) {
    const Fixture fixture;
    EXPECT_THAT(fixture.Check("esmini", "OSMPSensorViewOut", "lidar", "OSMPSensorViewIn").reason, HasSubstr("already connected"));
}

TEST(CanConnectTest, TypesOfFmusNotReadYetAreNotChecked) {
    Fixture fixture;
    fixture.interfaces.erase(kEsmini);
    EXPECT_TRUE(fixture.Check("esmini", "OSMPSensorViewOut", "camera", "OSMPSensorDataIn").allowed);
    EXPECT_TRUE(fixture.Check("esmini", "OSMPSensorViewOut", "writer", "OSMPIn").allowed);
}

TEST(CheckSystemTest, AValidSystemHasOnlyItsUnconnectedInputsAsWarnings) {
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("lidar", "OSMPSensorDataOut", "writer", "OSMPIn"));
    const auto issues = CheckSystem(fixture.document, fixture.interfaces, "system.ssd");
    EXPECT_TRUE(Issues(issues, Severity::kError).empty());
    const auto warnings = Issues(issues, Severity::kWarning);
    ASSERT_EQ(warnings.size(), 2U);  // the inputs of camera and generic
    EXPECT_EQ(warnings[0].component, "camera");
    EXPECT_EQ(warnings[0].port, "OSMPSensorDataIn");
    EXPECT_THAT(warnings[0].report.message, HasSubstr("not connected"));
    EXPECT_EQ(warnings[0].report.source, "system.ssd");
    EXPECT_FALSE(warnings[0].report.hint.empty());
    EXPECT_EQ(warnings[1].component, "generic");
}

TEST(CheckSystemTest, AConnectionOfIncompatibleTypesIsAnError) {
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "camera", "OSMPSensorDataIn"));
    fixture.document.connections.emplace_back(test::Link("camera", "OSMPTrafficCommandOut", "view", "OSMPIn[3]"));
    fixture.document.components[2].ports.push_back(test::In("OSMPIn[3]"));
    const auto errors = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError);
    ASSERT_EQ(errors.size(), 2U);
    EXPECT_EQ(errors[0].connection, std::optional<std::size_t>(3));
    EXPECT_THAT(errors[0].report.message, HasSubstr("SensorView cannot feed a SensorData input"));
    EXPECT_EQ(errors[1].connection, std::optional<std::size_t>(4));
}

TEST(CheckSystemTest, PortsTheFmuDoesNotHaveAreErrorsWhenConnected) {
    Fixture fixture;
    fixture.interfaces[kLidar] = test::Interface({test::Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView")});
    fixture.document.components[1].ports.push_back(test::Out("OSMPOldOut"));
    const auto issues = CheckSystem(fixture.document, fixture.interfaces, "system.ssd");
    const auto errors = Issues(issues, Severity::kError);
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].port, "OSMPSensorDataOut");
    EXPECT_TRUE(
        std::any_of(issues.begin(), issues.end(), [](const ssp::ValidationIssue& issue) { return issue.port == "OSMPOldOut" && issue.report.severity == Severity::kWarning; }));
}

TEST(CheckSystemTest, ChecksParametersAgainstTheFmu) {
    Fixture fixture;
    fmi::ParameterInfo range;
    range.name = "range";
    range.type = fmi::VariableType::kReal;
    fmi::ParameterInfo mode;
    mode.name = "mode";
    mode.type = fmi::VariableType::kEnumeration;
    auto lidar = std::make_shared<fmi::FmuInterface>(*fixture.interfaces[kLidar]);
    lidar->parameters = {range, mode};
    fixture.interfaces[kLidar] = lidar;
    fixture.document.components[1].parameters = {ssp::SsdParameter {"range", ssp::ParameterType::kInteger, "100", false, {}},
                                                 ssp::SsdParameter {"mode", ssp::ParameterType::kInteger, "2", false, {}},
                                                 ssp::SsdParameter {"unknown", ssp::ParameterType::kReal, "1", false, {}}};
    const auto issues = CheckSystem(fixture.document, fixture.interfaces, "system.ssd");
    const auto errors = Issues(issues, Severity::kError);
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].parameter, "range");
    EXPECT_THAT(errors[0].report.message, HasSubstr("type Real"));
    EXPECT_TRUE(
        std::any_of(issues.begin(), issues.end(), [](const ssp::ValidationIssue& issue) { return issue.parameter == "unknown" && issue.report.severity == Severity::kWarning; }));
}

TEST(CheckSystemTest, AnFmuThatCannotRunIsNotComparedPortByPort) {
    Fixture fixture;
    auto fmi3 = std::make_shared<fmi::FmuInterface>();
    fmi3->problems.push_back(report::Report {Severity::kError, kLidar, "FMI 3.0 is not supported.", "Use FMI 2.0."});
    fixture.interfaces[kLidar] = fmi3;
    EXPECT_TRUE(Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError).empty());
}

TEST(CheckSystemTest, AnFmuThatRunsOncePerProcessMayBeUsedOnce) {
    Fixture fixture;
    auto lidar = std::make_shared<fmi::FmuInterface>(*fixture.interfaces[kLidar]);
    lidar->instantiate_once_per_process = true;
    fixture.interfaces[kLidar] = lidar;
    EXPECT_TRUE(Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError).empty());
    fixture.document.components.push_back(test::FmuComponent("lidar2", kLidar, {test::In("OSMPSensorViewIn"), test::Out("OSMPSensorDataOut")}));
    fixture.document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "lidar2", "OSMPSensorViewIn"));
    const auto errors = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError);
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].component, "lidar2");
    EXPECT_THAT(errors[0].report.message, HasSubstr("only once per process"));
}

TEST(CheckSystemTest, ATraceWriterWithoutConnectionRecordsNothing) {
    const Fixture fixture;
    const auto warnings = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kWarning);

    const auto writer = std::find_if(warnings.begin(), warnings.end(), [](const ssp::ValidationIssue& issue) { return issue.component == "writer"; });
    ASSERT_NE(writer, warnings.end());
    EXPECT_EQ(writer->port, "OSMPIn");
    EXPECT_THAT(writer->report.message, HasSubstr("records nothing"));
    EXPECT_THAT(writer->report.hint, HasSubstr("Connect"));

    Fixture connected;
    connected.document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "writer", "OSMPIn"));
    const auto issues = CheckSystem(connected.document, connected.interfaces, "system.ssd");
    EXPECT_TRUE(std::none_of(issues.begin(), issues.end(), [](const ssp::ValidationIssue& issue) { return issue.component == "writer"; }));
}

TEST(CheckSystemTest, ATraceWriterWithoutOutputFolderIsAnError) {
    // A trace writer added to an untitled system has no folder; Run refuses it with a hint.
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "writer", "OSMPIn"));
    fixture.document.components.back().parameters.clear();
    const auto errors = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError);
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].component, "writer");
    EXPECT_EQ(errors[0].parameter, "output_folder");
    EXPECT_THAT(errors[0].report.message, HasSubstr("no output folder"));
    EXPECT_THAT(errors[0].report.hint, HasSubstr("properties panel"));

    fixture.document.components.back().parameters.push_back(ssp::SsdParameter {"output_folder", ssp::ParameterType::kString, "", true, {}});
    EXPECT_EQ(Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError).size(), 1U);
}

TEST(CheckSystemTest, ATraceWriterWithAnUnknownFormatIsAnError) {
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "writer", "OSMPIn"));
    fixture.document.components.back().parameters.push_back(ssp::SsdParameter {"format", ssp::ParameterType::kString, "txth", false, {}});
    const auto errors = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError);
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].component, "writer");
    EXPECT_EQ(errors[0].parameter, "format");
    EXPECT_THAT(errors[0].report.message, HasSubstr("unknown file format"));

    fixture.document.components.back().parameters.back().value = "mcap";
    EXPECT_TRUE(Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kError).empty());
}

TEST(CheckSystemTest, PortsTheFmuHasButTheNodeLacksAreAWarning) {
    // An FMU rebuilt with more ports asks for "Update Node".
    Fixture fixture;
    fixture.interfaces[kEsmini] =
        test::Interface({test::Port("OSMPSensorViewOut", OsmpPortKind::kOutput, "SensorView"), test::Port("OSMPGroundTruthOut", OsmpPortKind::kOutput, "GroundTruth")});
    const auto warnings = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kWarning);
    const auto esmini = std::find_if(warnings.begin(), warnings.end(), [](const ssp::ValidationIssue& issue) { return issue.component == "esmini"; });
    ASSERT_NE(esmini, warnings.end());
    EXPECT_THAT(esmini->report.message, HasSubstr("OSMPGroundTruthOut"));
    EXPECT_THAT(esmini->report.hint, HasSubstr("Update Node"));
}

TEST(CheckSystemTest, ASystemWithoutVisualizerShowsNothing) {
    Fixture fixture;
    fixture.document = Remove(fixture.document, {"view"}, {});
    const auto infos = Issues(CheckSystem(fixture.document, fixture.interfaces, "system.ssd"), Severity::kInfo);
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_THAT(infos[0].report.message, HasSubstr("no visualizer"));
    EXPECT_TRUE(CheckSystem(ssp::SsdDocument {}, {}, "empty.ssd").empty());
}

// esmini's OSMP FMU as the editor reads it: SensorView out, the closed-loop inputs, the scenario parameters.
struct EsminiFixture {
    ssp::SsdDocument document;
    InterfaceMap interfaces;

    EsminiFixture() {
        document.name = "esmini";
        document.components = {test::FmuComponent("scenario", kEsmini, {test::Out("OSMPSensorViewOut"), test::In("OSMPTrafficUpdateIn"), test::In("OSMPTrafficCommandUpdateIn")})};
        fmi::ParameterInfo xosc_path;
        xosc_path.name = "xosc_path";
        xosc_path.type = fmi::VariableType::kString;
        xosc_path.start = "";
        fmi::ParameterInfo esmini_args;
        esmini_args.name = "esmini_args";
        esmini_args.type = fmi::VariableType::kString;
        esmini_args.start = "";
        auto esmini = std::make_shared<fmi::FmuInterface>(
            *test::Interface({test::Port("OSMPSensorViewOut", OsmpPortKind::kOutput, "SensorView"), test::Port("OSMPTrafficUpdateIn", OsmpPortKind::kInput, "TrafficUpdate"),
                              test::Port("OSMPTrafficCommandUpdateIn", OsmpPortKind::kInput, "TrafficCommandUpdate")},
                             {xosc_path, esmini_args}));
        esmini->model_name = "esmini";
        interfaces[kEsmini] = esmini;
    }

    void SetScenario(const std::string& path) { document.components[0].parameters = {ssp::SsdParameter {"xosc_path", ssp::ParameterType::kString, path, true, {}}}; }

    [[nodiscard]] std::vector<ssp::ValidationIssue> Check() const { return CheckSystem(document, interfaces, "system.ssd"); }
};

TEST(CheckSystemTest, UnconnectedClosedLoopInputsAreInfos) {
    // TrafficUpdate and TrafficCommandUpdate inputs are optional.
    EsminiFixture fixture;
    fixture.SetScenario("/scenarios/a.xosc");

    const auto issues = fixture.Check();

    EXPECT_TRUE(Issues(issues, Severity::kWarning).empty());
    EXPECT_TRUE(Issues(issues, Severity::kError).empty());
    for (const char* port : {"OSMPTrafficUpdateIn", "OSMPTrafficCommandUpdateIn"}) {
        SCOPED_TRACE(port);
        EXPECT_TRUE(std::any_of(issues.begin(), issues.end(), [port](const ssp::ValidationIssue& issue) {
            return issue.component == "scenario" && issue.port == port && issue.report.severity == Severity::kInfo && issue.report.message.find("optional") != std::string::npos;
        }));
    }
}

TEST(CheckSystemTest, AnUnconnectedInputOfUnknownTypeStaysAWarning) {
    // Before the interface is read, the message type is not known.
    EsminiFixture fixture;
    fixture.interfaces.clear();

    const auto warnings = Issues(fixture.Check(), Severity::kWarning);

    EXPECT_EQ(warnings.size(), 2U);
}

TEST(CheckSystemTest, EsminiWithoutScenarioIsAnErrorWithAHint) {
    // Checked before the run, so that Run refuses the system.
    const EsminiFixture fixture;

    const auto errors = Issues(fixture.Check(), Severity::kError);

    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].component, "scenario");
    EXPECT_EQ(errors[0].parameter, "xosc_path");
    EXPECT_THAT(errors[0].report.message, HasSubstr("\"scenario\""));
    EXPECT_EQ(errors[0].report.hint, "Set the parameter xosc_path to an OpenSCENARIO file.");
}

TEST(CheckSystemTest, EsminiWithAScenarioHasNoError) {
    EsminiFixture fixture;
    fixture.SetScenario("/scenarios/a.xosc");

    EXPECT_TRUE(Issues(fixture.Check(), Severity::kError).empty());
}

TEST(CheckSystemTest, EsminiWithArgumentsHasNoError) {
    EsminiFixture fixture;
    fixture.document.components[0].parameters = {ssp::SsdParameter {"esmini_args", ssp::ParameterType::kString, "--osc /scenarios/a.xosc", false, {}}};

    EXPECT_TRUE(Issues(fixture.Check(), Severity::kError).empty());
}

}  // namespace
}  // namespace vecosim::editor
