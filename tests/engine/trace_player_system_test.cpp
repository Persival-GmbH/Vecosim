// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Systems with trace players run through SystemRunner: a played trace recorded again by a trace writer is unchanged,
// a test FMU receives the played messages, and problems of a trace player are reported while loading.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "cosim/simulation.h"
#include "engine/system_runner.h"
#include "engine_test_support.h"
#include "osi/trace_file_name.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::engine {

namespace {

using test::Connect;
using test::FilesIn;
using test::FmuNode;
using test::ReadRawFrames;
using test::Record;
using test::System;

std::filesystem::path Fixture(const std::string& name) { return std::filesystem::path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "mcap" / name; }

cosim::NodeModel PlayerNode(std::string name, const std::filesystem::path& trace, const std::string& channel = "") {
    cosim::NodeModel node;
    node.name = std::move(name);
    node.kind = cosim::NodeKind::kTracePlayer;
    node.parameters.push_back(cosim::ParameterValue {std::string(ssp::kTracePlayerTraceFile), trace.u8string(), true});
    if (!channel.empty()) {
        node.parameters.push_back(cosim::ParameterValue {std::string(ssp::kTracePlayerChannel), channel, false});
    }
    return node;
}

// SensorViews with timestamps 0, 0.1, ... s and their number as sensor id.
std::vector<std::string> Views(const std::size_t count) {
    std::vector<std::string> views;
    for (std::size_t index = 0; index < count; ++index) {
        osi3::SensorView view;
        view.mutable_version()->set_version_major(3);
        view.mutable_version()->set_version_minor(8);
        view.mutable_timestamp()->set_seconds(static_cast<std::int64_t>(index / 10));
        view.mutable_timestamp()->set_nanos(static_cast<std::uint32_t>((index % 10) * 100'000'000));
        view.mutable_sensor_id()->set_value(index + 1);
        views.push_back(view.SerializeAsString());
    }
    return views;
}

class TracePlayerSystemTest : public ::testing::Test {
   protected:
    void TearDown() override {
        if (HasFailure()) {
            for (const report::Report& report : collecting_.sink->Reports()) {
                std::cout << report::ToString(report.severity) << " " << report.source << ": " << report.message << " Hint: " << report.hint << '\n';
            }
        }
    }

    [[nodiscard]] std::filesystem::path Output() const { return temp_.Path() / "out"; }

    // A binary trace of SensorViews named after the naming convention.
    [[nodiscard]] std::filesystem::path BinaryTrace(const std::vector<std::string>& messages) const {
        const std::filesystem::path path = temp_.Path() / ("20260101T120000Z_sv_380_32112_" + std::to_string(messages.size()) + "_input.osi");
        vecosim::test::WriteTraceFile(path, messages);
        return path;
    }

    cosim::RunResult Run(cosim::SystemModel system) {
        EngineOptions options;
        options.temporary_directory = temp_.Path() / "tmp";
        SystemRunner runner(std::move(system), std::move(options), collecting_.reporter);
        runner.Load();
        const std::atomic<bool> stop {false};
        return runner.Run(stop);
    }

    void ExpectLoadError(cosim::SystemModel system, const std::string& source, const std::string& text) {
        EngineOptions options;
        options.temporary_directory = temp_.Path() / "tmp";
        SystemRunner runner(std::move(system), std::move(options), collecting_.reporter);
        EXPECT_THROW(runner.Load(), cosim::ConfigurationError);
        EXPECT_TRUE(Reported(report::Severity::kError, source, text)) << text;
    }

    [[nodiscard]] std::filesystem::path WrittenTrace() const {
        const std::vector<std::filesystem::path> files = FilesIn(Output());
        EXPECT_EQ(files.size(), 1U);
        return files.empty() ? std::filesystem::path() : files.front();
    }

    [[nodiscard]] bool Reported(const report::Severity severity, const std::string& source, const std::string& text) const {
        const auto reports = collecting_.sink->Reports();
        return std::any_of(reports.begin(), reports.end(),
                           [&](const report::Report& report) { return report.severity == severity && report.source == source && report.message.find(text) != std::string::npos; });
    }

    vecosim::test::CollectingReporter collecting_;

   private:
    vecosim::test::TempDirectory temp_;
};

}  // namespace

TEST_F(TracePlayerSystemTest, APlayedBinaryTraceIsRecordedUnchangedAndEndsTheRun) {
    const std::vector<std::string> views = Views(12);
    const auto system = System({PlayerNode("player", BinaryTrace(views)), test::TraceWriterNode("writer", Output())}, {Record("player", "OSMPOut", "writer")}, "100");

    EXPECT_EQ(Run(system), cosim::RunResult::kStoppedByComponent);

    const std::filesystem::path written = WrittenTrace();
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(written), osi::OsiMessageType::kSensorView);
    const auto parts = osi::ParseTraceFileName(written.filename().u8string());
    ASSERT_TRUE(parts);
    EXPECT_EQ(parts->osi_version, "380");  // the version of the played messages, written as digits
    EXPECT_EQ(ReadRawFrames(written), views);
    EXPECT_TRUE(Reported(report::Severity::kInfo, "player", "Played 12 messages"));
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 0U);
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kWarning), 0U);
}

TEST_F(TracePlayerSystemTest, AChannelOfAnMcapTraceIsRecordedUnchanged) {
    const auto system = System({PlayerNode("player", Fixture("sv_gt_zstd.mcap"), "Esmini.OSMPGroundTruth"), test::TraceWriterNode("writer", Output())},
                               {Record("player", "OSMPOut", "writer")}, "100");

    EXPECT_EQ(Run(system), cosim::RunResult::kStoppedByComponent);

    const std::filesystem::path written = WrittenTrace();
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(written), osi::OsiMessageType::kGroundTruth);
    const std::vector<std::string> frames = ReadRawFrames(written);
    ASSERT_EQ(frames.size(), 2U);
    osi3::GroundTruth second;
    ASSERT_TRUE(second.ParseFromString(frames[1]));
    EXPECT_EQ(second.host_vehicle_id().value(), 102U);
}

TEST_F(TracePlayerSystemTest, AnMcapRecordingIsPlayedBackUnchanged) {
    // Record a binary trace as .mcap, then play the .mcap and record it as .osi again.
    const std::vector<std::string> views = Views(6);
    cosim::NodeModel mcap_writer = test::TraceWriterNode("writer", Output() / "mcap");
    mcap_writer.parameters.push_back(cosim::ParameterValue {std::string(ssp::kTraceWriterFormat), "mcap", false});
    ASSERT_EQ(Run(System({PlayerNode("player", BinaryTrace(views)), mcap_writer}, {Record("player", "OSMPOut", "writer")}, "100")), cosim::RunResult::kStoppedByComponent);
    const std::vector<std::filesystem::path> recorded = FilesIn(Output() / "mcap");
    ASSERT_EQ(recorded.size(), 1U);
    EXPECT_EQ(recorded[0].extension(), ".mcap");
    const auto parts = osi::ParseTraceFileName(recorded[0].filename().u8string());
    ASSERT_TRUE(parts);
    EXPECT_EQ(parts->frames, 6U);
    EXPECT_EQ(parts->format, osi::TraceFileFormat::kMcap);

    // The channel is named after the recorded output, and it is the only one: no channel needs to be chosen.
    const auto replay = System({PlayerNode("player", recorded[0]), test::TraceWriterNode("writer", Output() / "osi")}, {Record("player", "OSMPOut", "writer")}, "100");
    ASSERT_EQ(Run(replay), cosim::RunResult::kStoppedByComponent);
    const std::vector<std::filesystem::path> replayed = FilesIn(Output() / "osi");
    ASSERT_EQ(replayed.size(), 1U);
    EXPECT_EQ(ReadRawFrames(replayed[0]), views);
    EXPECT_TRUE(Reported(report::Severity::kInfo, "player", "channel \"player.OSMPOut\""));
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 0U);
}

TEST_F(TracePlayerSystemTest, AnFmuReceivesThePlayedMessages) {
    // The test sensor runs at the trace's 10 Hz and wraps each received SensorView into its SensorData.
    const auto system = System({PlayerNode("player", BinaryTrace(Views(5))), FmuNode("sensor", "TestSensor", "1/10"), test::TraceWriterNode("writer", Output())},
                               {Connect("player", "OSMPOut", "sensor", "OSMPSensorViewIn"), Record("sensor", "OSMPSensorDataOut", "writer")}, "100");

    EXPECT_EQ(Run(system), cosim::RunResult::kStoppedByComponent);

    std::vector<std::uint64_t> received;
    for (const std::string& frame : ReadRawFrames(WrittenTrace())) {
        osi3::SensorData data;
        ASSERT_TRUE(data.ParseFromString(frame));
        ASSERT_EQ(data.sensor_view_size(), 1);
        received.push_back(data.sensor_view(0).sensor_id().value());
    }
    EXPECT_EQ(received, (std::vector<std::uint64_t> {1, 2, 3, 4, 5}));
}

TEST_F(TracePlayerSystemTest, ATracePlayerWithoutFileIsAnError) {
    cosim::NodeModel player = PlayerNode("player", "");
    player.parameters.clear();
    ExpectLoadError(System({player, test::TraceWriterNode("writer", Output())}, {Record("player", "OSMPOut", "writer")}, "1"), "player", "no trace file");
}

TEST_F(TracePlayerSystemTest, AMissingTraceIsAnErrorWhileLoading) {
    ExpectLoadError(
        System({PlayerNode("player", Output() / "20260101T120000Z_sv_380_32112_1_x.osi"), test::TraceWriterNode("writer", Output())}, {Record("player", "OSMPOut", "writer")}, "1"),
        "player", "cannot be played");
}

TEST_F(TracePlayerSystemTest, AnAmbiguousMcapTraceIsAnErrorWhileLoading) {
    ExpectLoadError(System({PlayerNode("player", Fixture("sv_gt_zstd.mcap")), test::TraceWriterNode("writer", Output())}, {Record("player", "OSMPOut", "writer")}, "1"), "player",
                    "2 OSI channels");
}

TEST_F(TracePlayerSystemTest, ATracePlayerHasNoInputs) {
    const std::filesystem::path trace = BinaryTrace(Views(2));
    ExpectLoadError(System({PlayerNode("first", trace), PlayerNode("second", trace)}, {Connect("first", "OSMPOut", "second", "OSMPIn")}, "1"), "second", "has no inputs");
}

TEST_F(TracePlayerSystemTest, ATracePlayerHasOnlyTheOutputOsmpOut) {
    ExpectLoadError(System({PlayerNode("player", BinaryTrace(Views(2))), test::TraceWriterNode("writer", Output())}, {Record("player", "OSMPSensorViewOut", "writer")}, "1"),
                    "player", "only has the output \"OSMPOut\"");
}

TEST_F(TracePlayerSystemTest, AnUnconnectedTracePlayerIsAWarning) {
    EXPECT_EQ(Run(System({PlayerNode("player", BinaryTrace(Views(2)))}, {}, "1")), cosim::RunResult::kStoppedByComponent);
    EXPECT_TRUE(Reported(report::Severity::kWarning, "player", "plays its trace to nobody"));
}

}  // namespace vecosim::engine
