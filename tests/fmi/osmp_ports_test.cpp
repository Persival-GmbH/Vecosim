// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_ports.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fmi_test_support.h"

namespace vecosim::fmi {
namespace {

using test::CollectingReporter;
using test::ReadTestFile;

constexpr const char* kSource = "model.fmu";

const OsmpPort* PortNamed(const std::vector<OsmpPort>& ports, const std::string& name) {
    const auto found = std::find_if(ports.begin(), ports.end(), [&name](const OsmpPort& port) { return port.name == name; });
    return found == ports.end() ? nullptr : &*found;
}

bool HasReportMentioning(const std::vector<report::Report>& reports, const report::Severity severity, const std::string& text) {
    return std::any_of(reports.begin(), reports.end(), [&](const report::Report& report) {
        return report.severity == severity && report.source == kSource && report.message.find(text) != std::string::npos && !report.hint.empty();
    });
}

class OsmpPortsTest : public ::testing::Test {
   protected:
    std::vector<OsmpPort> FindIn(const std::string& fixture) { return FindOsmpPorts(ParseModelDescription(ReadTestFile(fixture), kSource), collecting_.reporter, kSource); }

    [[nodiscard]] std::vector<report::Report> Reports() const { return collecting_.sink->Reports(); }

    CollectingReporter collecting_;
};

TEST_F(OsmpPortsTest, FindsTheOutputOfTheDummySource) {
    const auto ports = FindIn("osmp_dummy_source.xml");

    ASSERT_EQ(ports.size(), 1U);
    const OsmpPort& port = ports.front();
    EXPECT_EQ(port.name, "OSMPSensorViewOut");
    EXPECT_EQ(port.kind, OsmpPortKind::kOutput);
    EXPECT_EQ(port.message_type, "SensorView");
    EXPECT_EQ(port.osi_version, "3.8.0");
    EXPECT_EQ(port.value_references, (std::array<std::uint32_t, 3> {0, 1, 2}));
    EXPECT_TRUE(Reports().empty());
}

TEST_F(OsmpPortsTest, FindsThePortsAndConfigurationOfTheDummySensor) {
    const auto ports = FindIn("osmp_dummy_sensor.xml");

    ASSERT_EQ(ports.size(), 4U);
    EXPECT_EQ(ports.at(0).name, "OSMPSensorViewIn");
    EXPECT_EQ(ports.at(0).kind, OsmpPortKind::kInput);
    EXPECT_EQ(ports.at(0).message_type, "SensorView");
    EXPECT_EQ(ports.at(1).name, "OSMPSensorDataOut");
    EXPECT_EQ(ports.at(1).kind, OsmpPortKind::kOutput);
    EXPECT_EQ(ports.at(1).message_type, "SensorData");
    EXPECT_EQ(ports.at(1).value_references, (std::array<std::uint32_t, 3> {3, 4, 5}));
    EXPECT_EQ(ports.at(2).name, "OSMPSensorViewInConfigRequest");
    EXPECT_EQ(ports.at(2).kind, OsmpPortKind::kConfigRequest);
    EXPECT_EQ(ports.at(2).message_type, "SensorViewConfiguration");
    EXPECT_EQ(ports.at(3).name, "OSMPSensorViewInConfig");
    EXPECT_EQ(ports.at(3).kind, OsmpPortKind::kConfig);
    EXPECT_EQ(ports.at(3).value_references, (std::array<std::uint32_t, 3> {9, 10, 11}));
    EXPECT_TRUE(Reports().empty());
    EXPECT_TRUE(CheckConfigurationPorts(ports, kSource).empty());
}

// esmini's model description declares wrong MIME types for two variables; the OSMP name wins with a Warning.
TEST_F(OsmpPortsTest, TrustsTheOsmpNameOverAWrongMimeType) {
    const auto ports = FindIn("esmini.xml");

    ASSERT_EQ(ports.size(), 4U);
    EXPECT_EQ(PortNamed(ports, "OSMPTrafficUpdateIn")->message_type, "TrafficUpdate");
    EXPECT_EQ(PortNamed(ports, "OSMPSensorViewOut")->message_type, "SensorView");
    const OsmpPort* command = PortNamed(ports, "OSMPTrafficCommandOut");
    ASSERT_NE(command, nullptr);
    EXPECT_EQ(command->message_type, "TrafficCommand");
    EXPECT_EQ(command->kind, OsmpPortKind::kOutput);
    const OsmpPort* command_update = PortNamed(ports, "OSMPTrafficCommandUpdateIn");
    ASSERT_NE(command_update, nullptr);
    EXPECT_EQ(command_update->message_type, "TrafficCommandUpdate");
    EXPECT_EQ(command_update->kind, OsmpPortKind::kInput);

    const auto reports = Reports();
    EXPECT_EQ(reports.size(), 2U);
    EXPECT_TRUE(HasReportMentioning(reports, report::Severity::kWarning, "OSMPTrafficCommandOut declares the message type SensorView"));
    EXPECT_TRUE(HasReportMentioning(reports, report::Severity::kWarning, "OSMPTrafficCommandUpdateIn declares the message type TrafficUpdate"));
}

TEST_F(OsmpPortsTest, HandlesArrayIndicesWithAndWithoutBrackets) {
    const auto ports = FindIn("osmp_variants.xml");

    for (const std::string name : {"OSMPSensorDataIn[1]", "OSMPSensorDataIn[2]", "OSMPSensorDataIn3"}) {
        const OsmpPort* port = PortNamed(ports, name);
        ASSERT_NE(port, nullptr) << name;
        EXPECT_EQ(port->kind, OsmpPortKind::kInput);
        EXPECT_EQ(port->message_type, "SensorData");
        EXPECT_EQ(port->osi_version, "3.7.0") << "from the model-level OSMP annotation";
    }
    EXPECT_EQ(PortNamed(ports, "OSMPSensorDataIn[2]")->value_references, (std::array<std::uint32_t, 3> {3, 4, 5}));
}

TEST_F(OsmpPortsTest, KeepsPortsWithoutDeclaredTypeAndWarns) {
    const auto ports = FindIn("osmp_variants.xml");

    const OsmpPort* generic = PortNamed(ports, "OSIIn");
    ASSERT_NE(generic, nullptr);
    EXPECT_EQ(generic->kind, OsmpPortKind::kInput);
    EXPECT_TRUE(generic->message_type.empty());
    EXPECT_TRUE(HasReportMentioning(Reports(), report::Severity::kWarning, "message type of the OSMP variable OSIIn is unknown"));
}

TEST_F(OsmpPortsTest, TakesTheTypeFromTheMimeTypeOrALowerCaseName) {
    const auto ports = FindIn("osmp_variants.xml");

    EXPECT_EQ(PortNamed(ports, "Generic")->message_type, "TrafficCommand");
    EXPECT_EQ(PortNamed(ports, "Generic")->osi_version, "3.7.0");
    EXPECT_EQ(PortNamed(ports, "sensorview")->message_type, "SensorView");
    EXPECT_EQ(PortNamed(ports, "sensorview")->kind, OsmpPortKind::kOutput);
    EXPECT_EQ(PortNamed(ports, "OSMPSensorViewOut")->message_type, "SensorView");
}

TEST_F(OsmpPortsTest, SkipsIncompletePortsWithAnError) {
    const auto ports = FindIn("osmp_variants.xml");

    EXPECT_EQ(PortNamed(ports, "OSMPSensorDataOut"), nullptr);
    EXPECT_TRUE(HasReportMentioning(Reports(), report::Severity::kError, "OSMPSensorDataOut lacks OSMPSensorDataOut.size"));
}

TEST_F(OsmpPortsTest, SkipsPortsWithDuplicatePartsWithAnError) {
    const auto ports = FindIn("osmp_variants.xml");

    EXPECT_EQ(PortNamed(ports, "OSMPTrafficCommandIn"), nullptr);
    const auto reports = Reports();
    EXPECT_TRUE(HasReportMentioning(reports, report::Severity::kError, "OSMPTrafficCommandIn has a part more than once"));
    EXPECT_TRUE(HasReportMentioning(reports, report::Severity::kWarning, "OSMPTrafficCommandIn.extra is annotated as OSMPTrafficCommandIn.size"));
}

TEST_F(OsmpPortsTest, SkipsPortsWhosePartsAreNotIntegers) {
    const auto ports = FindIn("osmp_variants.xml");

    EXPECT_EQ(PortNamed(ports, "OSMPStreamingUpdateIn"), nullptr);
    EXPECT_TRUE(HasReportMentioning(Reports(), report::Severity::kError, "OSMPStreamingUpdateIn are not all Integer"));
}

TEST_F(OsmpPortsTest, UsesTheCausalityWhenTheNameContradictsIt) {
    const auto ports = FindIn("osmp_variants.xml");

    const OsmpPort* port = PortNamed(ports, "OSMPTrafficUpdateOut");
    ASSERT_NE(port, nullptr);
    EXPECT_EQ(port->kind, OsmpPortKind::kInput);
    EXPECT_EQ(port->message_type, "TrafficUpdate");
    EXPECT_TRUE(HasReportMentioning(Reports(), report::Severity::kWarning, "OSMPTrafficUpdateOut has the causality input"));
}

TEST_F(OsmpPortsTest, FindsGroundTruthInitAndConfigurationRequests) {
    const auto ports = FindIn("osmp_variants.xml");

    EXPECT_EQ(PortNamed(ports, "OSMPGroundTruthInit")->kind, OsmpPortKind::kGroundTruthInit);
    EXPECT_EQ(PortNamed(ports, "OSMPGroundTruthInit")->message_type, "GroundTruth");
    EXPECT_EQ(PortNamed(ports, "OSMPSensorViewInConfigRequest")->kind, OsmpPortKind::kConfigRequest);

    const auto configuration_reports = CheckConfigurationPorts(ports, kSource);
    ASSERT_EQ(configuration_reports.size(), 1U);
    EXPECT_EQ(configuration_reports.front().severity, report::Severity::kWarning);
    EXPECT_NE(configuration_reports.front().message.find("has no OSMPSensorViewInConfig."), std::string::npos) << configuration_reports.front().message;
}

TEST_F(OsmpPortsTest, IgnoresPlainVariablesEndingInSize) {
    EXPECT_EQ(PortNamed(FindIn("osmp_variants.xml"), "vehicle"), nullptr);
    EXPECT_TRUE(FindIn("no_osmp.xml").empty());
}

TEST_F(OsmpPortsTest, OnlyInformsAboutIncompleteGroupsOfOrdinaryVariables) {
    const ModelDescription description = ParseModelDescription(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><ModelVariables>
        <ScalarVariable name="gear.base.lo" valueReference="0" causality="output"><Integer/></ScalarVariable></ModelVariables></fmiModelDescription>)",
                                                               kSource);

    EXPECT_TRUE(FindOsmpPorts(description, collecting_.reporter, kSource).empty());
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 0U);
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kInfo), 1U);
}

TEST_F(OsmpPortsTest, WarnsAboutAnnotationsWithoutName) {
    const ModelDescription description = ParseModelDescription(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><ModelVariables>
        <ScalarVariable name="x" valueReference="0" causality="output"><Integer/><Annotations><Tool name="net.pmsf.osmp">
        <osmp:osmp-binary-variable name="" role="size" mime-type=""/></Tool></Annotations></ScalarVariable></ModelVariables></fmiModelDescription>)",
                                                               kSource);

    EXPECT_TRUE(FindOsmpPorts(description, collecting_.reporter, kSource).empty());
    EXPECT_TRUE(HasReportMentioning(Reports(), report::Severity::kWarning, "names no binary variable"));
}

TEST_F(OsmpPortsTest, KeepsTheOrderOfTheFirstVariables) {
    const auto ports = FindIn("osmp_variants.xml");

    std::vector<std::string> names;
    std::transform(ports.begin(), ports.end(), std::back_inserter(names), [](const OsmpPort& port) { return port.name; });
    EXPECT_EQ(names, (std::vector<std::string> {"OSMPSensorDataIn[1]", "OSMPSensorDataIn[2]", "OSMPSensorDataIn3", "OSIIn", "sensorview", "OSMPSensorViewOut",
                                                "OSMPTrafficUpdateOut", "OSMPGroundTruthInit", "OSMPSensorViewInConfigRequest", "Generic"}));
}

TEST_F(OsmpPortsTest, ReportsAConfigWithoutRequest) {
    std::vector<OsmpPort> ports(1);
    ports.front().name = "OSMPSensorViewInConfig";
    ports.front().kind = OsmpPortKind::kConfig;

    const auto reports = CheckConfigurationPorts(ports, kSource);

    ASSERT_EQ(reports.size(), 1U);
    EXPECT_NE(reports.front().message.find("OSMPSensorViewInConfigRequest"), std::string::npos);
}

TEST_F(OsmpPortsTest, PairsIndexedConfigurationPorts) {
    EXPECT_EQ(ConfigurationPortOfRequest("OSMPSensorViewInConfigRequest"), "OSMPSensorViewInConfig");
    EXPECT_EQ(ConfigurationPortOfRequest("OSMPSensorViewInConfigRequest[2]"), "OSMPSensorViewInConfig[2]");
    EXPECT_EQ(RequestPortOfConfiguration("OSMPSensorViewInConfig"), "OSMPSensorViewInConfigRequest");
    EXPECT_EQ(RequestPortOfConfiguration("OSMPSensorViewInConfig[2]"), "OSMPSensorViewInConfigRequest[2]");

    std::vector<OsmpPort> ports(3);
    ports.at(0).name = "OSMPSensorViewInConfigRequest[1]";
    ports.at(0).kind = OsmpPortKind::kConfigRequest;
    ports.at(1).name = "OSMPSensorViewInConfig[1]";
    ports.at(1).kind = OsmpPortKind::kConfig;
    ports.at(2).name = "OSMPSensorViewInConfig[2]";
    ports.at(2).kind = OsmpPortKind::kConfig;

    const auto reports = CheckConfigurationPorts(ports, kSource);

    ASSERT_EQ(reports.size(), 1U);
    EXPECT_NE(reports.front().message.find("OSMPSensorViewInConfigRequest[2]"), std::string::npos);
}

TEST(OsmpMimeTypeTest, ReadsTypeAndVersion) {
    const std::string mime_type = "application/x-open-simulation-interface; type=SensorView; version=3.8.0";

    EXPECT_EQ(MessageTypeOfMimeType(mime_type), "SensorView");
    EXPECT_EQ(OsiVersionOfMimeType(mime_type), "3.8.0");
    EXPECT_EQ(MessageTypeOfMimeType("application/x-open-simulation-interface;type=SensorData"), "SensorData");
    EXPECT_FALSE(OsiVersionOfMimeType("application/x-open-simulation-interface;type=SensorData"));
}

TEST(OsmpMimeTypeTest, IgnoresOtherMimeTypes) {
    EXPECT_FALSE(MessageTypeOfMimeType("application/octet-stream; type=SensorView"));
    EXPECT_FALSE(MessageTypeOfMimeType("application/x-open-simulation-interface"));
    EXPECT_FALSE(MessageTypeOfMimeType("application/x-open-simulation-interface; type="));
    EXPECT_FALSE(MessageTypeOfMimeType(""));
}

TEST(OsmpMimeTypeTest, MapsDisplayableMessageTypes) {
    EXPECT_EQ(ToOsiMessageType("SensorView"), osi::OsiMessageType::kSensorView);
    EXPECT_EQ(ToOsiMessageType("SensorData"), osi::OsiMessageType::kSensorData);
    EXPECT_EQ(ToOsiMessageType("GroundTruth"), osi::OsiMessageType::kGroundTruth);
    EXPECT_FALSE(ToOsiMessageType("TrafficCommand"));
    EXPECT_FALSE(ToOsiMessageType(""));
}

}  // namespace
}  // namespace vecosim::fmi
