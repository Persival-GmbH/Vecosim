// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The trace player in the editor model: its interface, adding and configuring it, the message type of its output,
// the checks of its trace file and its place in the layout.

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "editor/built_in_interfaces.h"
#include "editor/system_checks.h"
#include "editor/system_edits.h"
#include "editor/system_layout.h"
#include "editor/system_view.h"
#include "editor_test_support.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::editor {
namespace {

using fmi::OsmpPortKind;
using report::Severity;
using testing::HasSubstr;

constexpr const char* kSensorViewTrace = "20260101T120000Z_sv_380_32112_10_esmini.osi";
constexpr const char* kGroundTruthTrace = "20260101T120000Z_gt_380_32112_10_esmini.osi";

ssp::SsdComponent Player(const std::string& name, const std::string& trace_file) {
    ssp::SsdComponent player = test::BuiltIn(name, cosim::NodeKind::kTracePlayer, {test::Out("OSMPOut")});
    if (!trace_file.empty()) {
        player.parameters.push_back(ssp::SsdParameter {"trace_file", ssp::ParameterType::kString, trace_file, true, {}});
    }
    return player;
}

/// A trace player and a lidar (SensorView in) with the lidar's interface; the player's trace is written to a folder.
struct Fixture {
    vecosim::test::TempDirectory temp;
    ssp::SsdDocument document;
    InterfaceMap interfaces;

    explicit Fixture(const std::string& trace_name = kSensorViewTrace) {
        const std::filesystem::path trace = temp.Path() / trace_name;
        vecosim::test::WriteTraceFile(trace, {});
        document.components.push_back(Player("player", trace.generic_u8string()));
        document.components.push_back(test::FmuComponent("lidar", "/fmus/lidar.fmu", {test::In("OSMPSensorViewIn")}));
        interfaces["/fmus/lidar.fmu"] = test::Interface({test::Port("OSMPSensorViewIn", OsmpPortKind::kInput, "SensorView")});
    }

    [[nodiscard]] std::vector<ssp::ValidationIssue> Issues(const Severity severity) const {
        std::vector<ssp::ValidationIssue> found;
        for (const ssp::ValidationIssue& issue : CheckSystem(document, interfaces, "system.ssd")) {
            if (issue.report.severity == severity && issue.component == "player") {
                found.push_back(issue);
            }
        }
        return found;
    }
};

}  // namespace

TEST(TracePlayerEditingTest, TheInterfaceHasOneOutputAndTheTraceFileAndChannel) {
    const fmi::FmuInterface player = TracePlayerInterface();
    EXPECT_EQ(player.model_name, "Trace Player");
    ASSERT_EQ(player.ports.size(), 1U);
    EXPECT_EQ(player.ports[0].name, "OSMPOut");
    EXPECT_EQ(player.ports[0].kind, OsmpPortKind::kOutput);
    ASSERT_EQ(player.parameters.size(), 2U);
    EXPECT_EQ(player.parameters[0].name, "trace_file");
    EXPECT_TRUE(player.parameters[0].looks_like_path);
    EXPECT_EQ(player.parameters[1].name, "channel");
    EXPECT_FALSE(player.parameters[1].looks_like_path);
    EXPECT_EQ(BuiltInInterface(cosim::NodeKind::kTracePlayer).model_name, "Trace Player");
    EXPECT_FALSE(AcceptsMessageType(cosim::NodeKind::kTracePlayer, "SensorView"));
}

TEST(TracePlayerEditingTest, AddsTracePlayersWithUniqueNames) {
    ssp::SsdDocument document;
    document = AddBuiltIn(document, cosim::NodeKind::kTracePlayer, CanvasPoint {0, 0});
    document = AddBuiltIn(document, cosim::NodeKind::kTracePlayer, CanvasPoint {0, 100});
    ASSERT_EQ(document.components.size(), 2U);
    EXPECT_EQ(document.components[0].name, "TracePlayer");
    EXPECT_EQ(document.components[1].name, "TracePlayer_2");
    EXPECT_EQ(document.components[0].kind, cosim::NodeKind::kTracePlayer);
    ASSERT_EQ(document.components[0].ports.size(), 1U);
    EXPECT_EQ(document.components[0].ports[0].name, "OSMPOut");
    EXPECT_EQ(document.components[0].ports[0].direction, ssp::PortDirection::kOutput);
    EXPECT_TRUE(document.components[0].parameters.empty());
}

TEST(TracePlayerEditingTest, SetsTheTraceFileAsAPathAndTheChannel) {
    ssp::SsdDocument document;
    document.components.push_back(Player("player", ""));
    document = SetTraceFile(document, "player", "/traces/drive.mcap");
    document = SetTraceChannel(document, "player", "Esmini.OSMPSensorViewOut");
    EXPECT_EQ(TraceFileOf(document.components[0]), "/traces/drive.mcap");
    ASSERT_EQ(document.components[0].parameters.size(), 2U);
    EXPECT_TRUE(document.components[0].parameters[0].is_path);
    EXPECT_EQ(document.components[0].parameters[1].value, "Esmini.OSMPSensorViewOut");
    EXPECT_FALSE(document.components[0].parameters[1].is_path);

    document = SetTraceChannel(document, "player", "");
    document = SetTraceFile(document, "player", "");
    EXPECT_TRUE(document.components[0].parameters.empty());

    document.components.push_back(test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")}));
    EXPECT_THROW(SetTraceFile(document, "writer", "/x.osi"), EditError);
    EXPECT_THROW(SetTraceChannel(document, "writer", "x"), EditError);
}

TEST(TracePlayerEditingTest, ATracePlayerHasAStepSizeButATraceWriterHasNone) {
    ssp::SsdDocument document;
    document.components.push_back(Player("player", ""));
    document.components.push_back(test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")}));
    document = SetStepSize(document, "player", "1/30");
    EXPECT_EQ(document.components[0].step_size, "1/30");
    EXPECT_THROW(SetStepSize(document, "writer", "0.1"), EditError);
}

TEST(TracePlayerEditingTest, TheViewShowsKindRateAndTheTypeInTheNameOfABinaryTrace) {
    const Fixture fixture;
    const ssp::SsdComponent& player = fixture.document.components[0];
    EXPECT_EQ(KindName(cosim::NodeKind::kTracePlayer), "Trace player");
    EXPECT_EQ(RateText(player, nullptr), "rate of the trace");
    ssp::SsdComponent stepped = player;
    stepped.step_size = "0.05";
    EXPECT_EQ(RateText(stepped, nullptr), "0.05 s (20 Hz)");
    EXPECT_EQ(PortMessageType(fixture.document, fixture.interfaces, cosim::PortRef {"player", "OSMPOut"}), "SensorView");
    EXPECT_EQ(TracePlayerMessageType(Player("p", "/traces/drive.mcap")), std::nullopt);
    EXPECT_EQ(TracePlayerMessageType(Player("p", "/traces/recording.osi")), std::nullopt);
}

TEST(TracePlayerEditingTest, AWriterShowsTheTypeThePlayerSends) {
    Fixture fixture;
    fixture.document.components.push_back(test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")}));
    fixture.document.connections.emplace_back(test::Link("player", "OSMPOut", "writer", "OSMPIn"));
    EXPECT_EQ(PortMessageType(fixture.document, fixture.interfaces, cosim::PortRef {"writer", "OSMPIn"}), "SensorView");
}

TEST(TracePlayerEditingTest, ConnectionsFollowTheTypeOfABinaryTrace) {
    const Fixture views;
    EXPECT_TRUE(CanConnect(views.document, views.interfaces, cosim::PortRef {"player", "OSMPOut"}, cosim::PortRef {"lidar", "OSMPSensorViewIn"}).allowed);
    const Fixture truths(kGroundTruthTrace);
    const ConnectCheck refused = CanConnect(truths.document, truths.interfaces, cosim::PortRef {"player", "OSMPOut"}, cosim::PortRef {"lidar", "OSMPSensorViewIn"});
    EXPECT_FALSE(refused.allowed);
    EXPECT_THAT(refused.reason, HasSubstr("GroundTruth cannot feed a SensorView input"));
}

TEST(TracePlayerEditingTest, AnMcapTraceCanFeedAnyInputUntilItIsRead) {
    Fixture fixture;
    fixture.document.components[0].parameters[0].value = "/traces/drive.mcap";
    EXPECT_TRUE(CanConnect(fixture.document, fixture.interfaces, cosim::PortRef {"player", "OSMPOut"}, cosim::PortRef {"lidar", "OSMPSensorViewIn"}).allowed);
}

TEST(TracePlayerEditingTest, AConnectedPlayerWithAnExistingBinaryTraceHasNoProblems) {
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("player", "OSMPOut", "lidar", "OSMPSensorViewIn"));
    EXPECT_TRUE(fixture.Issues(Severity::kError).empty());
    EXPECT_TRUE(fixture.Issues(Severity::kWarning).empty());
}

TEST(TracePlayerEditingTest, AnUnconnectedPlayerIsAWarning) {
    const Fixture fixture;
    const auto warnings = fixture.Issues(Severity::kWarning);
    ASSERT_EQ(warnings.size(), 1U);
    EXPECT_EQ(warnings[0].port, "OSMPOut");
    EXPECT_THAT(warnings[0].report.message, HasSubstr("plays to nobody"));
}

TEST(TracePlayerEditingTest, AMissingOrUnusableTraceFileIsAnError) {
    Fixture fixture;
    fixture.document.connections.emplace_back(test::Link("player", "OSMPOut", "lidar", "OSMPSensorViewIn"));
    const auto message_for = [&fixture](const std::string& file) {
        fixture.document.components[0].parameters.clear();
        if (!file.empty()) {
            fixture.document.components[0].parameters.push_back(ssp::SsdParameter {"trace_file", ssp::ParameterType::kString, file, true, {}});
        }
        const auto errors = fixture.Issues(Severity::kError);
        EXPECT_EQ(errors.size(), 1U) << file;
        EXPECT_EQ(errors.empty() ? std::string() : errors[0].parameter, "trace_file");
        return errors.empty() ? std::string() : errors[0].report.message;
    };
    EXPECT_THAT(message_for(""), HasSubstr("has no trace file"));
    EXPECT_THAT(message_for((fixture.temp.Path() / "missing.mcap").generic_u8string()), HasSubstr("does not exist"));
    EXPECT_THAT(message_for("/traces/scenario.xosc"), HasSubstr("no binary (.osi) or multi channel (.mcap)"));
    const std::filesystem::path unnamed = fixture.temp.Path() / "recording.osi";
    vecosim::test::WriteTraceFile(unnamed, {});
    EXPECT_THAT(message_for(unnamed.generic_u8string()), HasSubstr("naming convention"));
}

TEST(TracePlayerEditingTest, APlayerIsLaidOutAsASource) {
    ssp::SsdDocument document;
    document.components.push_back(Player("player", "/t.mcap"));
    document.components.push_back(test::FmuComponent("lidar", "/lidar.fmu", {test::In("OSMPSensorViewIn"), test::Out("OSMPSensorDataOut")}));
    document.components.push_back(test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")}));
    document.connections = {test::Link("player", "OSMPOut", "lidar", "OSMPSensorViewIn"), test::Link("lidar", "OSMPSensorDataOut", "writer", "OSMPIn")};
    const auto columns = LayoutColumns(document);
    EXPECT_EQ(columns.at("player"), 0);
    EXPECT_EQ(columns.at("lidar"), 1);
    EXPECT_EQ(columns.at("writer"), 2);
}

}  // namespace vecosim::editor
