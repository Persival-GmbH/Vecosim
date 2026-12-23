// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_reader.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "ssd_test_support.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_writer.h"
#include "support/collecting_reporter.h"

namespace vecosim::ssp {
namespace {

using report::Severity;
using test::CountReports;
using test::Fmu;
using test::HasReport;
using test::Link;
using test::Ssd;
using test::Triple;

constexpr std::string_view kDirectory = "/project/systems";

SsdReadResult Parse(const std::string& xml) { return ParseSsd(xml, kDirectory, "system.ssd"); }

std::string SourceAndSensor(const std::string& sensor_content = "") {
    return Fmu("source", Triple("OSMPSensorViewOut", "output")) + Fmu("sensor", Triple("OSMPSensorViewIn", "input") + Triple("OSMPSensorDataOut", "output"), sensor_content);
}

SsdDocument DummySensor() {
    const SsdReadResult result = ParseSsd(test::ReadText(test::SsdDataDirectory() / "dummy_sensor.ssd"), "/project", "dummy_sensor.ssd");
    EXPECT_TRUE(result.reports.empty());
    return result.document.value_or(SsdDocument {});
}

TEST(SsdReaderTest, ReadsTheComponentsOfTheDummySensorSystem) {
    const SsdDocument document = DummySensor();
    EXPECT_EQ(document.name, "dummy_sensor");
    ASSERT_EQ(document.components.size(), 3U);
    const SsdComponent& source = document.components[0];
    EXPECT_EQ(source.kind, cosim::NodeKind::kFmu);
    EXPECT_EQ(source.source, "/project/fmus/OSMPDummySource.fmu");
    ASSERT_EQ(source.ports.size(), 1U);
    EXPECT_EQ(source.ports[0].name, "OSMPSensorViewOut");
    EXPECT_EQ(source.ports[0].direction, PortDirection::kOutput);
    EXPECT_EQ(source.step_size, "1/50");
    ASSERT_TRUE(source.geometry);
    EXPECT_EQ(source.geometry->x2, "160");

    const SsdComponent& writer = document.components[2];
    EXPECT_EQ(writer.kind, cosim::NodeKind::kTraceWriter);
    EXPECT_TRUE(writer.source.empty());
    ASSERT_EQ(writer.parameters.size(), 1U);
    EXPECT_TRUE(writer.parameters[0].is_path);
    EXPECT_EQ(writer.parameters[0].value, "/project/output");
}

TEST(SsdReaderTest, ReadsTheParametersOfTheDummySensorSystem) {
    const SsdDocument document = DummySensor();
    ASSERT_EQ(document.components.size(), 3U);
    const SsdComponent& sensor = document.components[1];
    ASSERT_EQ(sensor.parameters.size(), 1U);
    EXPECT_EQ(sensor.parameters[0].name, "nominalrange");
    EXPECT_EQ(sensor.parameters[0].type, ParameterType::kReal);
    EXPECT_EQ(sensor.parameters[0].value, "135");
    EXPECT_FALSE(sensor.parameters[0].is_path);
}

TEST(SsdReaderTest, ReadsTheConnectionsAndExperimentOfTheDummySensorSystem) {
    const SsdDocument document = DummySensor();
    ASSERT_EQ(document.connections.size(), 2U);
    EXPECT_EQ(document.connections[0].from.node, "source");
    EXPECT_EQ(document.connections[0].from.port, "OSMPSensorViewOut");
    EXPECT_EQ(document.connections[0].to.node, "sensor");
    EXPECT_EQ(document.connections[0].to.port, "OSMPSensorViewIn");
    EXPECT_EQ(document.connections[1].to.port, "OSMPIn");
    EXPECT_EQ(document.experiment.start_time, "0");
    EXPECT_EQ(document.experiment.stop_time, "10");
    EXPECT_EQ(document.experiment.end_type, cosim::EndType::kFirstComponent);
    EXPECT_FALSE(document.experiment.pacing);
}

TEST(SsdReaderTest, RejectsUriSources) {
    std::string xml = Ssd(Fmu("a", Triple("OSMPSensorViewOut", "output")));
    xml.replace(xml.find("a.fmu"), 5, "https://example.com/a.fmu");
    const SsdReadResult result = Parse(xml);
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "is the URI https://example.com/a.fmu"));
}

TEST(SsdReaderTest, KeepsTheStepSizeWhenALaterOpenMcxAnnotationHasNone) {
    const std::string annotation = R"(<ssd:Annotations><ssc:Annotation type="com.avl.model.connect.ssp.component"><mc:Component xmlns:mc="x" deltaTime="0.02"/>)"
                                   R"(</ssc:Annotation><ssc:Annotation type="com.avl.model.connect.ssp.component"/></ssd:Annotations>)";
    const SsdReadResult result = Parse(Ssd(Fmu("a", Triple("OSMPSensorViewOut", "output"), annotation)));
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->components[0].step_size, "0.02");
}

TEST(SsdReaderTest, ReadsTheEsminiExampleSystem) {
    const SsdReadResult result = ParseSsd(test::ReadText(test::SsdDataDirectory() / "esmini_example_system_structure.ssd"), "/esmini/OSMP_FMU", "ExampleSystemStructure.ssd");
    ASSERT_TRUE(result.document);
    const SsdDocument& document = *result.document;
    EXPECT_EQ(document.name, "Root-System");
    ASSERT_EQ(document.components.size(), 2U);
    EXPECT_EQ(document.components[0].name, "OSMP Dummy Sensor FMU");
    EXPECT_EQ(document.components[0].source, "/esmini/OSMP_FMU/resources/OSMPDummySensor.fmu");
    ASSERT_EQ(document.components[0].ports.size(), 2U);
    EXPECT_EQ(document.components[0].ports[1].name, "OSMPSensorDataOut");
    ASSERT_TRUE(document.components[0].geometry);
    EXPECT_EQ(document.components[0].geometry->x1, "-133.5");
    EXPECT_TRUE(document.components[0].parameters.empty());

    const SsdComponent& esmini = document.components[1];
    EXPECT_EQ(esmini.name, "esmini");
    ASSERT_EQ(esmini.parameters.size(), 2U);
    EXPECT_EQ(esmini.parameters[0].name, "xosc_path");
    EXPECT_EQ(esmini.parameters[0].value, "your/xosc/path.xosc");
    EXPECT_FALSE(esmini.parameters[0].is_path);  // Not listed as a path, so not resolved.
    EXPECT_EQ(esmini.parameters[1].type, ParameterType::kBoolean);
    EXPECT_EQ(esmini.step_size, "0.01");  // The common OpenMCx step size.
    EXPECT_EQ(document.components[0].step_size, "0.01");

    ASSERT_EQ(document.connections.size(), 1U);
    EXPECT_EQ(document.connections[0].from.node, "esmini");
    EXPECT_EQ(document.connections[0].to.node, "OSMP Dummy Sensor FMU");
    EXPECT_EQ(document.experiment.start_time, "0.0");
    EXPECT_FALSE(document.experiment.stop_time);
    EXPECT_EQ(document.experiment.end_type, cosim::EndType::kFirstComponent);  // From the OpenMCx task annotation.

    // The common OpenMCx step size is reported once; nothing else.
    ASSERT_EQ(result.reports.size(), 1U);
    EXPECT_EQ(result.reports[0].severity, Severity::kInfo);
    EXPECT_THAT(result.reports[0].message, testing::HasSubstr("0.01 s is used for 2 FMUs"));
}

TEST(SsdReaderTest, MatchesElementsByNamespaceNotPrefix) {
    const std::string xml =
        "<SystemStructureDescription xmlns=\"http://ssp-standard.org/SSP1/SystemStructureDescription\" xmlns:c=\"http://ssp-standard.org/SSP1/SystemStructureCommon\" "
        "version=\"1.0\" name=\"n\"><System name=\"s\"><Elements><Component name=\"a\" source=\"a.fmu\"><Connectors>"
        "<Connector name=\"OSMPSensorViewOut.base.lo\" kind=\"output\"><c:Integer/></Connector><Connector name=\"OSMPSensorViewOut.base.hi\" "
        "kind=\"output\"><c:Integer/></Connector>"
        "<Connector name=\"OSMPSensorViewOut.size\" kind=\"output\"><c:Integer/></Connector></Connectors></Component></Elements></System></SystemStructureDescription>";
    const SsdReadResult result = Parse(xml);
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->name, "s");
    ASSERT_EQ(result.document->components.size(), 1U);
    EXPECT_EQ(result.document->components[0].ports.size(), 1U);
}

TEST(SsdReaderTest, RejectsInvalidXml) {
    const SsdReadResult result = Parse("<ssd:SystemStructureDescription>\n<broken");
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "line 2"));
}

TEST(SsdReaderTest, RejectsOtherXmlFiles) {
    EXPECT_TRUE(HasReport(Parse("<fmiModelDescription/>").reports, Severity::kError, "not an SSD file"));
    const SsdReadResult no_system = Parse(R"(<ssd:SystemStructureDescription xmlns:ssd="http://ssp-standard.org/SSP1/SystemStructureDescription" version="1.0"/>)");
    EXPECT_TRUE(HasReport(no_system.reports, Severity::kError, "no system"));
}

TEST(SsdReaderTest, WarnsAboutOtherSspVersions) {
    std::string xml = Ssd(SourceAndSensor());
    xml.replace(xml.find(R"(version="1.0" name="test")"), 13, "version=\"3.0\"");
    const SsdReadResult result = Parse(xml);
    EXPECT_TRUE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "\"3.0\""));
}

TEST(SsdReaderTest, ResolvesPathParametersAndWarnsAboutAbsolutePaths) {
    const std::string parameters =
        "<ssd:ParameterBindings><ssd:ParameterBinding><ssd:ParameterValues><ssv:ParameterSet version=\"1.0\" name=\"p\"><ssv:Parameters>"
        "<ssv:Parameter name=\"scenario\"><ssv:String value=\"..\\scenarios\\a.xosc\"/></ssv:Parameter>"
        "<ssv:Parameter name=\"log\"><ssv:String value=\"/tmp/log.txt\"/></ssv:Parameter>"
        "<ssv:Parameter name=\"args\"><ssv:String value=\"--osc x.xosc\"/></ssv:Parameter>"
        "</ssv:Parameters></ssv:ParameterSet></ssd:ParameterValues></ssd:ParameterBinding></ssd:ParameterBindings>"
        "<ssd:Annotations><ssc:Annotation type=\"de.persival.vecosim\"><vc:Paths><vc:Path parameter=\"scenario\"/><vc:Path parameter=\"log\"/>"
        "<vc:Path parameter=\"missing\"/></vc:Paths></ssc:Annotation></ssd:Annotations>";
    std::string xml = Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output"), parameters));
    xml.replace(xml.find("source.fmu"), 10, "C:\\fmus\\source.fmu");
    const SsdReadResult result = Parse(xml);
    ASSERT_TRUE(result.document);
    const SsdComponent& component = result.document->components[0];
    EXPECT_EQ(component.source, "C:/fmus/source.fmu");
    EXPECT_EQ(component.parameters[0].value, "/project/scenarios/a.xosc");
    EXPECT_TRUE(component.parameters[0].is_path);
    EXPECT_EQ(component.parameters[1].value, "/tmp/log.txt");
    EXPECT_EQ(component.parameters[2].value, "--osc x.xosc");
    EXPECT_FALSE(component.parameters[2].is_path);
    // Absolute paths outside the SSD folder are accepted and kept absolute when saving.
    EXPECT_FALSE(HasReport(result.reports, Severity::kWarning, "absolute path"));
    EXPECT_TRUE(result.document->absolute_outside_paths);
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "\"missing\""));
    EXPECT_TRUE(test::AllComplete(result.reports));
}

TEST(SsdReaderTest, TreatsTheTraceWriterOutputFolderAsAPath) {
    const std::string writer = R"(<ssd:Component name="w" type="application/x-vecosim-trace-writer" source="urn:de.persival.vecosim:trace-writer"><ssd:Connectors>)" +
                               Triple("OSMPIn", "input") +
                               "</ssd:Connectors><ssd:ParameterBindings><ssd:ParameterBinding><ssd:ParameterValues><ssv:ParameterSet version=\"1.0\" name=\"p\"><ssv:Parameters>"
                               "<ssv:Parameter name=\"output_folder\"><ssv:String value=\"out\"/></ssv:Parameter></ssv:Parameters></ssv:ParameterSet></ssd:ParameterValues>"
                               "</ssd:ParameterBinding></ssd:ParameterBindings></ssd:Component>";
    const SsdReadResult result = Parse(Ssd(writer));
    ASSERT_TRUE(result.document);
    EXPECT_TRUE(result.document->components[0].parameters[0].is_path);
    EXPECT_EQ(result.document->components[0].parameters[0].value, "/project/systems/out");
    EXPECT_FALSE(result.document->absolute_outside_paths);
    EXPECT_TRUE(result.reports.empty());
}

TEST(SsdReaderTest, ReadsATracePlayerWithItsTraceFileAsAPathAndWritesItBack) {
    // The trace file is a path even without Vecosim's list of path parameters, as for a hand-written file.
    const std::string player = R"(<ssd:Component name="p" type="application/x-vecosim-trace-player" source="urn:de.persival.vecosim:trace-player"><ssd:Connectors>)" +
                               Triple("OSMPOut", "output") +
                               "</ssd:Connectors><ssd:ParameterBindings><ssd:ParameterBinding><ssd:ParameterValues><ssv:ParameterSet version=\"1.0\" name=\"p\"><ssv:Parameters>"
                               "<ssv:Parameter name=\"trace_file\"><ssv:String value=\"traces/drive.mcap\"/></ssv:Parameter>"
                               "<ssv:Parameter name=\"channel\"><ssv:String value=\"Esmini.OSMPSensorViewOut\"/></ssv:Parameter></ssv:Parameters></ssv:ParameterSet>"
                               "</ssd:ParameterValues></ssd:ParameterBinding></ssd:ParameterBindings></ssd:Component>";
    const SsdReadResult result = Parse(Ssd(player));
    ASSERT_TRUE(result.document);
    EXPECT_TRUE(result.reports.empty());
    const SsdComponent& component = result.document->components[0];
    EXPECT_EQ(component.kind, cosim::NodeKind::kTracePlayer);
    ASSERT_EQ(component.ports.size(), 1U);
    EXPECT_EQ(component.ports[0].direction, PortDirection::kOutput);
    ASSERT_EQ(component.parameters.size(), 2U);
    EXPECT_TRUE(component.parameters[0].is_path);
    EXPECT_EQ(component.parameters[0].value, "/project/systems/traces/drive.mcap");
    EXPECT_FALSE(component.parameters[1].is_path);

    const std::string written = FormatSsd(*result.document, kDirectory, "system.ssd");
    EXPECT_NE(written.find(R"(type="application/x-vecosim-trace-player" source="urn:de.persival.vecosim:trace-player")"), std::string::npos) << written;
    EXPECT_NE(written.find(R"(value="traces/drive.mcap")"), std::string::npos) << written;
    const SsdReadResult again = Parse(written);
    ASSERT_TRUE(again.document);
    EXPECT_EQ(*again.document, *result.document);
}

TEST(SsdReaderTest, AnAbsolutePathInsideTheFolderKeepsRelativePaths) {
    std::string xml = Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output")));
    xml.replace(xml.find("source.fmu"), 10, "/project/systems/source.fmu");
    const SsdReadResult result = Parse(xml);
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->components[0].source, "/project/systems/source.fmu");
    EXPECT_FALSE(result.document->absolute_outside_paths);
}

TEST(SsdReaderTest, ReadsTheGroundTruthInputOfTheVisualizer) {
    const std::string view = R"(<ssd:Component name="view" type="application/x-vecosim-visualizer" source="urn:de.persival.vecosim:visualizer"><ssd:Connectors>)" +
                             Triple("OSMPIn[1]", "input") + Triple("OSMPIn[2]", "input") +
                             R"(</ssd:Connectors><ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Component groundTruthInput="OSMPIn[2]"/></ssc:Annotation>)"
                             "</ssd:Annotations></ssd:Component>";
    const SsdReadResult result = Parse(Ssd(view));
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->components[0].ground_truth_input, "OSMPIn[2]");
    EXPECT_TRUE(result.reports.empty());

    const SsdReadResult unknown = Parse(
        Ssd(test::Fmu("source", Triple("OSMPSensorViewOut", "output")) +
            R"(<ssd:Component name="view" type="application/x-vecosim-visualizer" source="urn:de.persival.vecosim:visualizer"><ssd:Connectors>)" + Triple("OSMPIn[1]", "input") +
            R"(</ssd:Connectors><ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Component groundTruthInput="OSMPIn[3]"/></ssc:Annotation>)"
            "</ssd:Annotations></ssd:Component>"));
    EXPECT_TRUE(HasReport(unknown.reports, Severity::kError, "\"OSMPIn[3]\" of the visualizer \"view\" is not one of its inputs"));
}

TEST(SsdReaderTest, WarnsAboutAWrongBuiltInSource) {
    const std::string writer = R"(<ssd:Component name="w" type="application/x-vecosim-trace-writer" source="writer.fmu"><ssd:Connectors>)" + Triple("OSMPIn", "input") +
                               "</ssd:Connectors></ssd:Component>";
    const SsdReadResult result = Parse(Ssd(writer));
    ASSERT_TRUE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "\"writer.fmu\" of the built-in node"));
}

TEST(SsdReaderTest, ReadsOpenMcxSettingsAsFallback) {
    const std::string annotation =
        "<ssd:Annotations><ssc:Annotation type=\"com.avl.model.connect.ssp.component\" xmlns:mc=\"com.avl.model.connect.ssp.component\"><mc:Component deltaTime=\"0.02\"/>"
        "</ssc:Annotation></ssd:Annotations>";
    const std::string experiment =
        "<ssd:DefaultExperiment startTime=\"0.0\" stopTime=\"5\"><ssd:Annotations><ssc:Annotation type=\"com.avl.model.connect.ssp.task\" "
        "xmlns:mc=\"com.avl.model.connect.ssp.task\">"
        "<mc:Task stepType=\"sequential\" deltaTime=\"0.1\" endType=\"end_time\"/></ssc:Annotation></ssd:Annotations></ssd:DefaultExperiment>";
    const SsdReadResult result = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output"), annotation), "", experiment));
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->components[0].step_size, "0.02");
    EXPECT_EQ(result.document->experiment.end_type, cosim::EndType::kEndTime);
    EXPECT_EQ(result.document->experiment.stop_time, "5");
    EXPECT_FALSE(HasReport(result.reports, Severity::kInfo, "common OpenMCx step size"));  // No FMU without its own step size.
}

TEST(SsdReaderTest, UsesTheCommonOpenMcxStepSizeLast) {
    const auto component_step = [](const std::string& type, const std::string& settings) {
        return R"(<ssd:Annotations><ssc:Annotation type=")" + type + R"(">)" + settings + "</ssc:Annotation></ssd:Annotations>";
    };
    const std::string elements =
        Fmu("own", Triple("OSMPSensorViewOut", "output"), component_step("de.persival.vecosim", R"(<vc:Component stepSize="1/30"/>)")) +
        Fmu("openmcx", Triple("OSMPSensorViewOut", "output"), component_step("com.avl.model.connect.ssp.component", R"(<mc:Component xmlns:mc="x" deltaTime="0.02"/>)")) +
        Fmu("common", Triple("OSMPSensorViewOut", "output")) +
        R"(<ssd:Component name="w" type="application/x-vecosim-trace-writer" source="urn:de.persival.vecosim:trace-writer"/>)";
    const std::string experiment = R"(<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type="com.avl.model.connect.ssp.task"><mc:Task xmlns:mc="x" deltaTime="0.050"/>)"
                                   R"(</ssc:Annotation></ssd:Annotations></ssd:DefaultExperiment>)";
    const SsdReadResult result = Parse(Ssd(elements, "", experiment));
    ASSERT_TRUE(result.document);
    const std::vector<SsdComponent>& components = result.document->components;
    EXPECT_EQ(components[0].step_size, "1/30");
    EXPECT_EQ(components[1].step_size, "0.02");
    EXPECT_EQ(components[2].step_size, "0.050");  // As written.
    EXPECT_FALSE(components[3].step_size);        // Built-in nodes are event-driven.
    EXPECT_EQ(test::CountReports(result.reports, Severity::kInfo), 1U);
    EXPECT_TRUE(HasReport(result.reports, Severity::kInfo, "0.050 s is used for 1 FMU without"));
}

TEST(SsdReaderTest, PrefersVecosimSettingsOverOpenMcx) {
    const std::string annotation =
        "<ssd:Annotations><ssc:Annotation type=\"com.avl.model.connect.ssp.component\"><mc:Component xmlns:mc=\"x\" deltaTime=\"0.02\"/></ssc:Annotation>"
        "<ssc:Annotation type=\"de.persival.vecosim\"><vc:Component stepSize=\"1/30\"/></ssc:Annotation></ssd:Annotations>";
    const std::string experiment =
        "<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type=\"de.persival.vecosim\"><vc:Experiment endType=\"first-component\" pacing=\"unlimited\"/></ssc:Annotation>"
        "<ssc:Annotation type=\"com.avl.model.connect.ssp.task\"><mc:Task xmlns:mc=\"x\" endType=\"end_time\"/></ssc:Annotation></ssd:Annotations></ssd:DefaultExperiment>";
    const SsdReadResult result = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output"), annotation), "", experiment));
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->components[0].step_size, "1/30");
    EXPECT_EQ(result.document->experiment.end_type, cosim::EndType::kFirstComponent);
    EXPECT_EQ(result.document->experiment.pacing, cosim::PacingMode::kUnlimited);
    EXPECT_TRUE(result.reports.empty());
}

TEST(SsdReaderTest, RejectsUnknownSettings) {
    const std::string experiment =
        "<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type=\"de.persival.vecosim\"><vc:Experiment endType=\"never\" pacing=\"fast\"/></ssc:Annotation>"
        "</ssd:Annotations></ssd:DefaultExperiment>";
    const SsdReadResult result = Parse(Ssd(SourceAndSensor(), "", experiment));
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "end type \"never\""));
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "pacing mode \"fast\""));

    const std::string openmcx =
        "<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type=\"com.avl.model.connect.ssp.task\"><mc:Task xmlns:mc=\"x\" endType=\"later\"/></ssc:Annotation>"
        "</ssd:Annotations></ssd:DefaultExperiment>";
    EXPECT_TRUE(HasReport(Parse(Ssd(SourceAndSensor(), "", openmcx)).reports, Severity::kWarning, "\"later\""));
}

TEST(SsdReaderTest, ReadsTheExecutionSettings) {
    const std::string annotation =
        R"(<ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Component stepSize="0.1" excludeFromParallelExecution="1"/></ssc:Annotation></ssd:Annotations>)";
    const std::string experiment = R"(<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Experiment execution="parallel"/></ssc:Annotation>)"
                                   "</ssd:Annotations></ssd:DefaultExperiment>";
    const SsdReadResult result = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output"), annotation), "", experiment));
    ASSERT_TRUE(result.document);
    EXPECT_TRUE(result.document->components[0].exclude_from_parallel);
    EXPECT_EQ(result.document->experiment.execution, cosim::ExecutionMode::kParallel);
    EXPECT_TRUE(result.reports.empty());

    const SsdReadResult plain = Parse(Ssd(SourceAndSensor()));
    ASSERT_TRUE(plain.document);
    EXPECT_FALSE(plain.document->experiment.execution);
    EXPECT_FALSE(plain.document->components[0].exclude_from_parallel);
}

TEST(SsdReaderTest, RejectsUnknownExecutionSettings) {
    const std::string annotation =
        R"(<ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Component excludeFromParallelExecution="maybe"/></ssc:Annotation></ssd:Annotations>)";
    const std::string experiment = R"(<ssd:DefaultExperiment><ssd:Annotations><ssc:Annotation type="de.persival.vecosim"><vc:Experiment execution="threaded"/></ssc:Annotation>)"
                                   "</ssd:Annotations></ssd:DefaultExperiment>";
    const SsdReadResult result = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output"), annotation), "", experiment));
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "execution mode \"threaded\""));
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "\"maybe\" of excludeFromParallelExecution"));
}

TEST(SsdReaderTest, GroupsTriplesIntoOneConnection) {
    const SsdReadResult result = Parse(Ssd(SourceAndSensor(), Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn")));
    ASSERT_TRUE(result.document);
    ASSERT_EQ(result.document->connections.size(), 1U);
    EXPECT_EQ(result.document->connections[0].from.port, "OSMPSensorViewOut");
}

TEST(SsdReaderTest, RejectsIncompleteTriples) {
    const std::string connectors =
        "<ssd:Connector name=\"OSMPSensorViewOut.base.lo\" kind=\"output\"><ssc:Integer/></ssd:Connector>"
        "<ssd:Connector name=\"OSMPSensorViewOut.size\" kind=\"output\"><ssc:Integer/></ssd:Connector>";
    const SsdReadResult result =
        Parse(Ssd(Fmu("source", connectors) + Fmu("sensor", Triple("OSMPSensorViewIn", "input")), Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn")));
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "connector OSMPSensorViewOut.base.hi is missing"));
    // The connections of the rejected port are not reported again.
    EXPECT_EQ(CountReports(result.reports, Severity::kError), 1U);
}

TEST(SsdReaderTest, RejectsTriplesWithMixedKindsOrDuplicates) {
    std::string mixed = Triple("OSMPSensorViewOut", "output");
    mixed.replace(mixed.rfind("output"), 6, "input");
    EXPECT_TRUE(HasReport(Parse(Ssd(Fmu("a", mixed))).reports, Severity::kError, "both input and output"));
    const std::string duplicate = Triple("OSMPSensorViewOut", "output") + R"(<ssd:Connector name="OSMPSensorViewOut.size" kind="output"><ssc:Integer/></ssd:Connector>)";
    EXPECT_TRUE(HasReport(Parse(Ssd(Fmu("a", duplicate))).reports, Severity::kError, "OSMPSensorViewOut.size more than once"));
}

TEST(SsdReaderTest, RejectsCrossedAndIncompleteConnections) {
    std::string crossed = Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn");
    crossed.replace(crossed.find("OSMPSensorViewIn.base.lo"), 24, "OSMPSensorViewIn.base.hi");
    const SsdReadResult crossed_result = Parse(Ssd(SourceAndSensor(), crossed));
    EXPECT_FALSE(crossed_result.document);
    EXPECT_TRUE(HasReport(crossed_result.reports, Severity::kError, "connects base.lo to base.hi"));
    EXPECT_EQ(CountReports(crossed_result.reports, Severity::kError), 1U);

    const std::string incomplete = test::Connection("source", "OSMPSensorViewOut.base.lo", "sensor", "OSMPSensorViewIn.base.lo") +
                                   test::Connection("source", "OSMPSensorViewOut.size", "sensor", "OSMPSensorViewIn.size");
    EXPECT_TRUE(HasReport(Parse(Ssd(SourceAndSensor(), incomplete)).reports, Severity::kError, "the connection of base.hi is missing"));

    const std::string doubled =
        Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn") + test::Connection("source", "OSMPSensorViewOut.size", "sensor", "OSMPSensorViewIn.size");
    EXPECT_TRUE(HasReport(Parse(Ssd(SourceAndSensor(), doubled)).reports, Severity::kError, "more than once"));
}

TEST(SsdReaderTest, RejectsConnectionsToUnknownConnectors) {
    const SsdReadResult unknown_connector = Parse(Ssd(SourceAndSensor(), Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn[1]")));
    EXPECT_FALSE(unknown_connector.document);
    EXPECT_TRUE(HasReport(unknown_connector.reports, Severity::kError, "unknown connector \"OSMPSensorViewIn[1].base.lo\""));
    const SsdReadResult unknown_element = Parse(Ssd(SourceAndSensor(), Link("source", "OSMPSensorViewOut", "camera", "OSMPSensorViewIn")));
    EXPECT_TRUE(HasReport(unknown_element.reports, Severity::kError, "unknown component \"camera\""));
    const SsdReadResult system_connector = Parse(Ssd(SourceAndSensor(), R"(<ssd:Connection startConnector="x" endElement="sensor" endConnector="OSMPSensorViewIn.size"/>)"));
    EXPECT_TRUE(HasReport(system_connector.reports, Severity::kError, "connector of the system itself"));
}

TEST(SsdReaderTest, IgnoresSignalConnectorsUnlessConnected) {
    const std::string others =
        "<ssd:Connector name=\"valid\" kind=\"output\"><ssc:Boolean/></ssd:Connector>"
        "<ssd:Connector name=\"OSMPSensorViewOut\" kind=\"output\"><ssc:Binary/></ssd:Connector>";
    const std::string sensor = Fmu("sensor", Triple("OSMPSensorViewIn", "input") + R"(<ssd:Connector name="enabled" kind="input"><ssc:Boolean/></ssd:Connector>)");
    const SsdReadResult ignored = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output") + others) + sensor));
    ASSERT_TRUE(ignored.document);
    EXPECT_EQ(ignored.document->components[0].ports.size(), 1U);
    EXPECT_TRUE(HasReport(ignored.reports, Severity::kWarning, "The connectors valid, OSMPSensorViewOut of \"source\" are not OSMP ports"));

    const SsdReadResult connected = Parse(Ssd(Fmu("source", Triple("OSMPSensorViewOut", "output") + others) + sensor, test::Connection("source", "valid", "sensor", "enabled")));
    EXPECT_FALSE(connected.document);
    EXPECT_TRUE(HasReport(connected.reports, Severity::kError, "connects \"valid\", which is not part of an OSMP port"));
    EXPECT_FALSE(HasReport(connected.reports, Severity::kWarning, "valid,"));

    const SsdReadResult binary = Parse(Ssd(Fmu("source", others) + Fmu("sensor", R"(<ssd:Connector name="OSMPSensorViewIn" kind="input"><ssc:Binary/></ssd:Connector>)"),
                                           test::Connection("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn")));
    EXPECT_TRUE(HasReport(binary.reports, Severity::kError, "Binary connector \"OSMPSensorViewOut\"; Binary connectors are not supported yet"));
}

TEST(SsdReaderTest, AcceptsConnectionsWrittenFromInputToOutput) {
    // Start and end do not imply the direction of the data flow (SSP 1.0); OpenMCx files mix both.
    const std::string connections = test::Connection("sensor", "OSMPSensorViewIn.base.lo", "source", "OSMPSensorViewOut.base.lo") +
                                    test::Connection("source", "OSMPSensorViewOut.base.hi", "sensor", "OSMPSensorViewIn.base.hi") +
                                    test::Connection("sensor", "OSMPSensorViewIn.size", "source", "OSMPSensorViewOut.size");
    const SsdReadResult result = Parse(Ssd(SourceAndSensor(), connections));
    ASSERT_TRUE(result.document);
    ASSERT_EQ(result.document->connections.size(), 1U);
    EXPECT_EQ(result.document->connections[0].from.node, "source");
    EXPECT_EQ(result.document->connections[0].to.port, "OSMPSensorViewIn");
}

TEST(SsdReaderTest, IgnoresConnectionsOfConfigurationVariables) {
    const std::string request =
        "<ssd:Connector name=\"OSMPSensorViewInConfigRequest.base.lo\" kind=\"calculatedParameter\"><ssc:Integer/></ssd:Connector>"
        "<ssd:Connector name=\"OSMPSensorViewInConfigRequest.size\" kind=\"calculatedParameter\"><ssc:Integer/></ssd:Connector>";
    const std::string source_request =
        "<ssd:Connector name=\"OSMPSensorViewInConfigRequest.base.lo\" kind=\"parameter\"><ssc:Integer/></ssd:Connector>"
        "<ssd:Connector name=\"OSMPSensorViewInConfigRequest.size\" kind=\"parameter\"><ssc:Integer/></ssd:Connector>";
    const std::string elements = Fmu("source", Triple("OSMPSensorViewOut", "output") + source_request) + Fmu("sensor", Triple("OSMPSensorViewIn", "input") + request);
    const std::string connections = test::Connection("sensor", "OSMPSensorViewInConfigRequest.base.lo", "source", "OSMPSensorViewInConfigRequest.base.lo") +
                                    test::Connection("sensor", "OSMPSensorViewInConfigRequest.size", "source", "OSMPSensorViewInConfigRequest.size") +
                                    Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn");
    const SsdReadResult result = Parse(Ssd(elements, connections));
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->connections.size(), 1U);
    ASSERT_EQ(result.reports.size(), 1U);
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "between OSMP configuration variables is ignored"));
}

TEST(SsdReaderTest, RejectsUnsupportedElements) {
    const std::string nested = "<ssd:System name=\"inner\"/>";
    const SsdReadResult nested_result = Parse(Ssd(SourceAndSensor() + nested, Link("source", "OSMPSensorViewOut", "inner", "OSMPSensorViewIn")));
    EXPECT_TRUE(HasReport(nested_result.reports, Severity::kError, "nested system \"inner\""));
    EXPECT_EQ(CountReports(nested_result.reports, Severity::kError), 1U);  // Connections to it are not reported again.

    const SsdReadResult ssp = Parse(Ssd(R"(<ssd:Component name="sub" type="application/x-ssp-definition" source="sub.ssd"/>)"));
    EXPECT_TRUE(HasReport(ssp.reports, Severity::kError, "is a nested system"));
    const SsdReadResult dictionary = Parse(Ssd(R"(<ssd:SignalDictionaryReference name="dict" dictionary="d"/>)"));
    EXPECT_TRUE(HasReport(dictionary.reports, Severity::kError, "\"dict\" (ssd:SignalDictionaryReference) is not supported"));
    const SsdReadResult unknown = Parse(Ssd(R"(<ssd:Component name="m" type="application/x-matlab" source="m.slx"/>)"));
    EXPECT_TRUE(HasReport(unknown.reports, Severity::kError, "unsupported type \"application/x-matlab\""));
    const SsdReadResult model_exchange = Parse(Ssd(R"(<ssd:Component name="me" source="me.fmu" implementation="ModelExchange"/>)"));
    EXPECT_TRUE(HasReport(model_exchange.reports, Severity::kError, "Model Exchange"));
}

TEST(SsdReaderTest, RejectsUnsupportedParameters) {
    const auto with_binding = [](const std::string& binding) {
        return Parse(Ssd(Fmu("a", Triple("OSMPSensorViewOut", "output"), "<ssd:ParameterBindings>" + binding + "</ssd:ParameterBindings>"))).reports;
    };
    EXPECT_TRUE(HasReport(with_binding("<ssd:ParameterBinding source=\"values.ssv\"/>"), Severity::kError, "external file \"values.ssv\""));
    EXPECT_TRUE(HasReport(with_binding("<ssd:ParameterBinding><ssd:ParameterMapping/></ssd:ParameterBinding>"), Severity::kWarning, "parameter mapping"));
    const std::string enumeration =
        "<ssd:ParameterBinding><ssd:ParameterValues><ssv:ParameterSet version=\"1.0\" name=\"p\"><ssv:Parameters><ssv:Parameter name=\"mode\"><ssv:Enumeration value=\"x\"/>"
        "</ssv:Parameter><ssv:Parameter name=\"empty\"/></ssv:Parameters></ssv:ParameterSet></ssd:ParameterValues></ssd:ParameterBinding>";
    const std::vector<report::Report> reports = with_binding(enumeration);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"mode\" of the component \"a\" has the unsupported type Enumeration"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"empty\" of the component \"a\" has no value"));
}

TEST(SsdReaderTest, WarnsAboutSystemParametersAndConnectors) {
    std::string xml = Ssd(SourceAndSensor());
    xml.replace(xml.find("<ssd:Elements>"), 14,
                "<ssd:Connectors><ssd:Connector name=\"x\" kind=\"input\"><ssc:Real/></ssd:Connector></ssd:Connectors><ssd:ParameterBindings><ssd:ParameterBinding>"
                "<ssd:ParameterValues><ssv:ParameterSet version=\"1.0\" name=\"p\"><ssv:Parameters><ssv:Parameter name=\"g\"><ssv:Real value=\"9.81\"/></ssv:Parameter>"
                "</ssv:Parameters></ssv:ParameterSet></ssd:ParameterValues></ssd:ParameterBinding></ssd:ParameterBindings><ssd:Elements>");
    const SsdReadResult result = Parse(xml);
    ASSERT_TRUE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "connectors of the system itself"));
    EXPECT_TRUE(HasReport(result.reports, Severity::kWarning, "parameters of the system itself"));
}

TEST(SsdReaderTest, ReportsValidationErrors) {
    const std::string fan_in = Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn") + Link("source2", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn");
    const SsdReadResult result = Parse(Ssd(SourceAndSensor() + Fmu("source2", Triple("OSMPSensorViewOut", "output")), fan_in));
    EXPECT_FALSE(result.document);
    EXPECT_TRUE(HasReport(result.reports, Severity::kError, "\"sensor\".OSMPSensorViewIn has more than one connection"));
}

TEST(SsdReaderTest, EveryProblemHasAHint) {
    const std::string bad = Ssd(SourceAndSensor() + R"(<ssd:System name="inner"/><ssd:Component name="m" type="x" source="m"/>)",
                                Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn") + Link("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"),
                                R"(<ssd:DefaultExperiment startTime="5" stopTime="1"/>)");
    const SsdReadResult result = Parse(bad);
    EXPECT_GE(result.reports.size(), 3U);
    EXPECT_TRUE(test::AllComplete(result.reports));
}

TEST(SsdReaderTest, ReadsFilesAndSubmitsTheProblems) {
    test::CollectingReporter collecting;
    const SsdDocument document = ReadSsdDocument(test::SsdDataDirectory() / "esmini_example_system_structure.ssd", collecting.reporter);
    EXPECT_EQ(document.components.size(), 2U);
    EXPECT_EQ(collecting.sink->Count(Severity::kInfo), 1U);
    EXPECT_EQ(document.components[0].source, NormalizePath(std::filesystem::absolute(test::SsdDataDirectory() / "resources" / "OSMPDummySensor.fmu").generic_u8string()));
}

TEST(SsdReaderTest, ThrowsASummaryAfterSubmittingTheErrors) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "vecosim_ssd_reader_test_errors.ssd";
    {
        std::ofstream stream(file, std::ios::binary);
        stream << Ssd(R"(<ssd:System name="a"/><ssd:System name="b"/>)");
    }
    test::CollectingReporter collecting;
    try {
        ReadSsdDocument(file, collecting.reporter);
        FAIL() << "No exception";
    } catch (const cosim::ConfigurationError& error) {
        EXPECT_THAT(error.Report().message, testing::HasSubstr("2 errors"));
        EXPECT_FALSE(error.Report().hint.empty());
    }
    EXPECT_EQ(collecting.sink->Count(Severity::kError), 2U);
    std::filesystem::remove(file);
}

TEST(SsdReaderTest, ThrowsForMissingFiles) {
    test::CollectingReporter collecting;
    EXPECT_THROW(ReadSsdDocument(std::filesystem::temp_directory_path() / "vecosim_does_not_exist.ssd", collecting.reporter), cosim::ConfigurationError);
}

}  // namespace
}  // namespace vecosim::ssp
