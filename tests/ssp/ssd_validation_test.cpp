// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_validation.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "ssd_test_support.h"

namespace vecosim::ssp {
namespace {

using report::Severity;
using test::HasReport;

SsdComponent Component(const std::string& name, const cosim::NodeKind kind, std::vector<SsdPort> ports) {
    SsdComponent component;
    component.name = name;
    component.kind = kind;
    component.source = kind == cosim::NodeKind::kFmu ? "/x/" + name + ".fmu" : "";
    component.ports = std::move(ports);
    return component;
}

/// source -> sensor, with a trace writer and a visualizer.
SsdDocument ValidDocument() {
    SsdDocument document;
    document.components.push_back(Component("source", cosim::NodeKind::kFmu, {{"OSMPSensorViewOut", PortDirection::kOutput}}));
    document.components.push_back(Component("sensor", cosim::NodeKind::kFmu, {{"OSMPSensorViewIn", PortDirection::kInput}, {"OSMPSensorDataOut", PortDirection::kOutput}}));
    document.components.push_back(Component("writer", cosim::NodeKind::kTraceWriter, {{"OSMPIn", PortDirection::kInput}}));
    document.components.push_back(Component("view", cosim::NodeKind::kVisualizer, {{"OSMPIn[1]", PortDirection::kInput}, {"OSMPIn[12]", PortDirection::kInput}}));
    document.connections = {{{"source", "OSMPSensorViewOut"}, {"sensor", "OSMPSensorViewIn"}},
                            {{"sensor", "OSMPSensorDataOut"}, {"writer", "OSMPIn"}},
                            {{"source", "OSMPSensorViewOut"}, {"view", "OSMPIn[1]"}}};
    document.experiment.start_time = "0";
    document.experiment.stop_time = "1/3";
    return document;
}

std::vector<report::Report> Validate(const SsdDocument& document) {
    std::vector<report::Report> reports = ValidateDocument(document, "system.ssd");
    EXPECT_TRUE(test::AllComplete(reports));
    return reports;
}

TEST(SsdValidationTest, AcceptsAValidDocument) { EXPECT_TRUE(Validate(ValidDocument()).empty()); }

TEST(SsdValidationTest, ParsesNumbersAsInXmlSchema) {
    EXPECT_EQ(ParseReal("135"), 135.0);
    EXPECT_EQ(ParseReal("+0.25"), 0.25);
    EXPECT_EQ(ParseReal("-1.5e3"), -1500.0);
    EXPECT_FALSE(ParseReal(""));
    EXPECT_FALSE(ParseReal("1,5"));
    EXPECT_FALSE(ParseReal("INF"));
    EXPECT_FALSE(ParseReal("nan"));
    EXPECT_EQ(ParseInteger("-42"), -42);
    EXPECT_EQ(ParseInteger("+7"), 7);
    EXPECT_FALSE(ParseInteger("2147483648"));
    EXPECT_FALSE(ParseInteger("1.0"));
    EXPECT_EQ(ParseBoolean("1"), true);
    EXPECT_EQ(ParseBoolean("false"), false);
    EXPECT_FALSE(ParseBoolean("True"));
}

TEST(SsdValidationTest, RejectsDuplicateOrEmptyNames) {
    SsdDocument document = ValidDocument();
    document.components.push_back(Component("source", cosim::NodeKind::kFmu, {}));
    document.components.push_back(Component("", cosim::NodeKind::kFmu, {}));
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"source\" is used more than once"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "has no name"));
}

TEST(SsdValidationTest, RejectsFmusWithoutSource) {
    SsdDocument document = ValidDocument();
    document.components[0].source.clear();
    EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "\"source\" has no FMU file"));
}

TEST(SsdValidationTest, RejectsASecondVisualizer) {
    SsdDocument document = ValidDocument();
    document.components.push_back(Component("view 2", cosim::NodeKind::kVisualizer, {}));
    document.components.push_back(Component("view 3", cosim::NodeKind::kVisualizer, {}));
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "more than one visualizer"));
    EXPECT_EQ(test::CountReports(reports, Severity::kError), 1U);
}

TEST(SsdValidationTest, ChecksBuiltInPorts) {
    SsdDocument document = ValidDocument();
    document.components[2].ports.push_back({"OSMPOut", PortDirection::kOutput});
    document.components[3].ports.push_back({"OSMPIn[0]", PortDirection::kInput});
    document.components[3].ports.push_back({"OSMPIn", PortDirection::kInput});
    document.components[3].ports.push_back({"OSMPIn[01]", PortDirection::kInput});
    document.components[3].ports.push_back({"OSMPIn[2]", PortDirection::kOutput});
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "has the port \"OSMPOut\"; a trace writer only has the input"));
    for (const char* port : {"\"OSMPIn[0]\"", "\"OSMPIn\";", "\"OSMPIn[01]\"", "\"OSMPIn[2]\""}) {
        EXPECT_TRUE(HasReport(reports, Severity::kError, std::string("visualizer \"view\" has the port ") + port)) << port;
    }
    document = ValidDocument();
    document.components[2].ports.clear();
    document.connections.erase(document.connections.begin() + 1);
    EXPECT_TRUE(HasReport(Validate(document), Severity::kWarning, "records nothing"));
}

TEST(SsdValidationTest, ChecksTheGroundTruthInput) {
    // an input of the visualizer, and only there.
    SsdDocument document = ValidDocument();
    document.components[3].ground_truth_input = "OSMPIn[12]";
    EXPECT_TRUE(Validate(document).empty()) << "declared, even if not connected";
    for (const char* input : {"OSMPIn[2]", "OSMPIn", "camera"}) {
        document.components[3].ground_truth_input = input;
        EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "is not one of its inputs")) << input;
    }
    document = ValidDocument();
    document.components[1].ground_truth_input = "OSMPSensorViewIn";
    EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "only a visualizer has one"));
}

TEST(SsdValidationTest, RejectsDuplicatePorts) {
    SsdDocument document = ValidDocument();
    document.components[0].ports.push_back({"OSMPSensorViewOut", PortDirection::kOutput});
    EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "declared more than once"));
}

TEST(SsdValidationTest, ChecksConnections) {
    SsdDocument document = ValidDocument();
    document.connections.push_back({{"sensor", "OSMPSensorViewIn"}, {"source", "OSMPSensorViewOut"}});
    document.connections.push_back({{"camera", "Out"}, {"sensor", "Missing"}});
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "starts at an input"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "ends at an output"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "Connection 5 starts at the unknown component \"camera\""));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "Connection 5 ends at the unknown port \"Missing\""));
}

TEST(SsdValidationTest, RejectsFanIn) {
    SsdDocument document = ValidDocument();
    document.connections.push_back({{"sensor", "OSMPSensorDataOut"}, {"view", "OSMPIn[1]"}});
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"view\".OSMPIn[1] has more than one connection"));
    // Fan-out is fine.
    document = ValidDocument();
    document.connections.push_back({{"source", "OSMPSensorViewOut"}, {"view", "OSMPIn[12]"}});
    EXPECT_TRUE(Validate(document).empty());
}

TEST(SsdValidationTest, ChecksNumbers) {
    SsdDocument document = ValidDocument();
    document.components[0].step_size = "0";
    document.components[1].step_size = "fast";
    document.components[0].geometry = SsdGeometry {"0", "0", "1O0", "80"};
    document.experiment.start_time = "zero";
    document.experiment.stop_time = "ten";
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "step size \"0\" of \"source\""));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "step size \"fast\" of \"sensor\""));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "contains \"1O0\""));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "start time \"zero\""));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "stop time \"ten\""));
}

TEST(SsdValidationTest, RequiresTheStopTimeAfterTheStartTime) {
    SsdDocument document = ValidDocument();
    document.experiment.start_time = "2";
    document.experiment.stop_time = "2.0";
    EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "not after the start time"));
    document.experiment.start_time.reset();
    document.experiment.stop_time = "-1";
    EXPECT_TRUE(HasReport(Validate(document), Severity::kError, "not after the start time"));
}

TEST(SsdValidationTest, ChecksParameters) {
    SsdDocument document = ValidDocument();
    document.components[0].parameters = {{"range", ParameterType::kReal, "far", false}, {"count", ParameterType::kInteger, "1.5", false},
                                         {"on", ParameterType::kBoolean, "yes", false}, {"count", ParameterType::kInteger, "2", false},
                                         {"limit", ParameterType::kReal, "3", true},    {"name", ParameterType::kString, "", true}};
    const auto reports = Validate(document);
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"far\" of the parameter \"range\" of \"source\" is not a valid Real value"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"1.5\" of the parameter \"count\" of \"source\" is not a valid Integer value"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"yes\" of the parameter \"on\" of \"source\" is not a valid Boolean value"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"count\" of \"source\" is set more than once"));
    EXPECT_TRUE(HasReport(reports, Severity::kError, "\"limit\" of \"source\" is marked as a path but is not a String value"));
    EXPECT_EQ(test::CountReports(reports, Severity::kError), 5U);
}

// The issue whose message contains the text; fails the test if there is none.
const ValidationIssue* FindIssue(const std::vector<ValidationIssue>& issues, const std::string& part) {
    const auto found = std::find_if(issues.begin(), issues.end(), [&part](const ValidationIssue& issue) { return issue.report.message.find(part) != std::string::npos; });
    EXPECT_NE(found, issues.end()) << part;
    return found == issues.end() ? nullptr : &*found;
}

// Expects the issue with the message part to have exactly these subjects.
void ExpectSubject(const std::vector<ValidationIssue>& issues, const std::string& part, const std::string& component, const std::string& port, const std::string& parameter = "",
                   const std::optional<std::size_t> connection = std::nullopt) {
    const ValidationIssue* issue = FindIssue(issues, part);
    if (issue == nullptr) {
        return;
    }
    EXPECT_EQ(issue->component, component) << part;
    EXPECT_EQ(issue->port, port) << part;
    EXPECT_EQ(issue->parameter, parameter) << part;
    EXPECT_EQ(issue->connection, connection) << part;
}

TEST(SsdValidationIssuesTest, ReportsTheSameProblemsAsValidateDocument) {
    SsdDocument document = ValidDocument();
    document.components[0].step_size = "0";
    document.connections.push_back({{"sensor", "OSMPSensorViewIn"}, {"camera", "Out"}});
    const std::vector<report::Report> reports = ValidateDocument(document, "system.ssd");
    const std::vector<ValidationIssue> issues = ValidateDocumentIssues(document, "system.ssd");
    ASSERT_EQ(issues.size(), reports.size());
    for (std::size_t i = 0; i < issues.size(); ++i) {
        EXPECT_EQ(issues[i].report.message, reports[i].message);
        EXPECT_EQ(issues[i].report.hint, reports[i].hint);
        EXPECT_EQ(issues[i].report.severity, reports[i].severity);
        EXPECT_EQ(issues[i].report.source, "system.ssd");
    }
}

TEST(SsdValidationIssuesTest, NamesTheSubjectOfEveryCheck) {
    SsdDocument document = ValidDocument();
    document.experiment.start_time = "zero";
    document.experiment.stop_time = "ten";
    document.components[0].step_size = "0";
    document.components[0].geometry = SsdGeometry {"0", "0", "1O0", "80"};
    document.components[0].ports.push_back({"OSMPSensorViewOut", PortDirection::kOutput});
    document.components[0].parameters = {{"range", ParameterType::kReal, "far", false}, {"range", ParameterType::kReal, "1", false}, {"limit", ParameterType::kReal, "3", true}};
    document.components[1].source.clear();
    document.components[1].ground_truth_input = "OSMPSensorViewIn";
    document.components[2].ports.push_back({"OSMPOut", PortDirection::kOutput});
    document.components[3].ports.push_back({"OSMPIn", PortDirection::kInput});
    document.components[3].ground_truth_input = "OSMPIn[7]";
    document.components.push_back(Component("source", cosim::NodeKind::kFmu, {}));
    document.components.push_back(Component("", cosim::NodeKind::kFmu, {}));
    document.components.push_back(Component("view 2", cosim::NodeKind::kVisualizer, {}));
    document.components.push_back(Component("writer 2", cosim::NodeKind::kTraceWriter, {}));
    document.connections.push_back({{"sensor", "OSMPSensorViewIn"}, {"source", "OSMPSensorViewOut"}});  // 3
    document.connections.push_back({{"camera", "Out"}, {"sensor", "Missing"}});                         // 4
    document.connections.push_back({{"sensor", "OSMPSensorDataOut"}, {"view", "OSMPIn[1]"}});           // 5

    const std::vector<ValidationIssue> issues = ValidateDocumentIssues(document, "system.ssd");

    ExpectSubject(issues, "start time \"zero\"", "", "");
    ExpectSubject(issues, "stop time \"ten\" is not a number", "", "");
    ExpectSubject(issues, "\"source\" is used more than once", "source", "");
    ExpectSubject(issues, "A component has no name", "", "");
    ExpectSubject(issues, "more than one visualizer", "view 2", "");
    ExpectSubject(issues, "\"sensor\" has no FMU file", "sensor", "");
    ExpectSubject(issues, "step size \"0\"", "source", "");
    ExpectSubject(issues, "contains \"1O0\"", "source", "");
    ExpectSubject(issues, "declared more than once", "source", "OSMPSensorViewOut");
    ExpectSubject(issues, "has the port \"OSMPOut\"", "writer", "OSMPOut");
    ExpectSubject(issues, "has the port \"OSMPIn\"", "view", "OSMPIn");
    ExpectSubject(issues, "\"writer 2\" has no input", "writer 2", "");
    ExpectSubject(issues, "only a visualizer has one", "sensor", "");
    ExpectSubject(issues, "\"OSMPIn[7]\" of the visualizer", "view", "OSMPIn[7]");
    ExpectSubject(issues, R"("far" of the parameter "range")", "source", "", "range");
    ExpectSubject(issues, R"("range" of "source" is set more than once)", "source", "", "range");
    ExpectSubject(issues, R"("limit" of "source" is marked as a path)", "source", "", "limit");
    ExpectSubject(issues, "starts at an input", "", "", "", 3);
    ExpectSubject(issues, "ends at an output", "", "", "", 3);
    ExpectSubject(issues, "Connection 5 starts at the unknown component", "", "", "", 4);
    ExpectSubject(issues, "Connection 5 ends at the unknown port", "", "", "", 4);
    ExpectSubject(issues, "OSMPIn[1] has more than one connection", "view", "OSMPIn[1]", "", 5);
}

TEST(SsdValidationTest, ATracePlayerOnlyHasTheOutputOsmpOut) {
    SsdDocument document = ValidDocument();
    document.components.push_back(Component("player", cosim::NodeKind::kTracePlayer, {{"OSMPOut", PortDirection::kOutput}}));
    EXPECT_TRUE(Validate(document).empty());

    document.components.back().ports.push_back({"OSMPIn", PortDirection::kInput});
    EXPECT_TRUE(HasReport(Validate(document), report::Severity::kError, "only has the output \"OSMPOut\""));

    document.components.back().ports.clear();
    EXPECT_TRUE(HasReport(Validate(document), report::Severity::kWarning, "plays to nobody"));
}

}  // namespace
}  // namespace vecosim::ssp
