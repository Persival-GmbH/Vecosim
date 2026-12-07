// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The vecosim-cli executable end to end: it runs as a child
// process without a display, its exit codes are checked, it is interrupted with SIGINT and crashed by an FMU, and the
// dummy sensor test system is compared with its reference trace.

#include "cli_process.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "osi_sensordata.pb.h"
#include <gtest/gtest.h>

#include "cli_test_support.h"
#include "osi/trace_reader.h"
#include "support/temp_directory.h"

#include <google/protobuf/util/field_comparator.h>
#include <google/protobuf/util/message_differencer.h>

namespace vecosim::cli {
namespace {

using engine::test::ReadFile;
using engine::test::RealParameter;

constexpr int kExitSuccess = 0;
constexpr int kExitRunFailed = 1;
constexpr int kExitConfigurationError = 2;
constexpr int kExitInterrupted = 130;
/// Tolerance for floating-point fields compared with a reference trace: relative, and absolute for values near zero.
constexpr double kFloatFraction = 1e-12;
constexpr double kFloatMargin = 1e-12;

using test::CliProcess;
using test::Contains;
using test::kPollInterval;
using test::kProcessTimeout;

class CliProcessTest : public ::testing::Test {
   protected:
    int Run(const std::vector<std::string>& arguments) {
        CliProcess process(arguments, temp_.Path() / ("call" + std::to_string(calls_++)));
        const int exit_code = process.Wait();
        out_ = process.Out();
        err_ = process.Err();
        return exit_code;
    }

    [[nodiscard]] std::vector<std::string> RunArguments(const std::filesystem::path& ssd) const { return {"run", ssd.u8string(), "--log-file", Log().u8string()}; }

    [[nodiscard]] std::filesystem::path Folder() const { return temp_.Path() / "system"; }

    [[nodiscard]] std::filesystem::path Output() const { return Folder() / "output"; }

    [[nodiscard]] std::filesystem::path Log() const { return temp_.Path() / "run.log"; }

    vecosim::test::TempDirectory temp_;
    int calls_ = 0;
    std::string out_;
    std::string err_;
};

TEST_F(CliProcessTest, RunsWithoutADisplay) {
    // TestSource -> TestSensor -> trace writer, the equivalent of the dummy sensor test system that runs with
    // every protobuf library.
    const auto ssd = test::WriteTestSystem(Folder(), "2");

    EXPECT_EQ(Run(RunArguments(ssd)), kExitSuccess) << err_;

    EXPECT_TRUE(err_.empty()) << err_;
    EXPECT_TRUE(Contains(out_, "The run completed.")) << out_;
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(test::FramesInName(traces.front()), 20U);
    osi::TraceReader reader(traces.front(), osi::OsiMessageType::kSensorData);
    ASSERT_EQ(reader.FrameCount(), 20U);
    // TestSensor stamps the end of the step it saw: the last step runs from 1.9 s to 2 s.
    const osi3::SensorData last = reader.ReadFrame(19);
    EXPECT_EQ(last.timestamp().seconds(), 2);
    EXPECT_EQ(last.timestamp().nanos(), 0U);
}

TEST_F(CliProcessTest, ExitCodes) {
    EXPECT_EQ(Run({"--version"}), kExitSuccess);
    EXPECT_EQ(Run({"run"}), kExitConfigurationError);
    EXPECT_TRUE(Contains(err_, "Hint:")) << err_;

    // No end time.
    const auto ssd = test::WriteTestSystem(Folder(), std::nullopt);
    EXPECT_EQ(Run(RunArguments(ssd)), kExitConfigurationError);
    EXPECT_TRUE(Contains(err_, "no end time")) << err_;

    // Running again keeps the earlier output.
    auto arguments = RunArguments(ssd);
    arguments.insert(arguments.end(), {"--end-time", "0.2"});
    EXPECT_EQ(Run(arguments), kExitSuccess) << err_;
    EXPECT_EQ(Run(arguments), kExitSuccess) << err_;
}

TEST_F(CliProcessTest, AnFmuErrorGivesExitCode1AndAClosedTrace) {
    const auto ssd = test::WriteTestSystem(Folder(), "1", {RealParameter("error_at", 0.3)});

    EXPECT_EQ(Run(RunArguments(ssd)), kExitRunFailed);

    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_TRUE(test::FramesInName(traces.front())) << traces.front();
}

#ifndef _WIN32
// Starts a run with real-time pacing, which keeps it going long enough, and waits until it runs.
CliProcess StartLongRun(const std::filesystem::path& ssd, const std::filesystem::path& log, const std::filesystem::path& folder) {
    const std::vector<std::string> arguments {"run", ssd.u8string(), "--log-file", log.u8string(), "--pacing", "realtime"};
    CliProcess process(arguments, folder);
    const auto deadline = std::chrono::steady_clock::now() + kProcessTimeout;
    while (!Contains(ReadFile(log), "The run starts") && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(kPollInterval);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return process;
}

TEST_F(CliProcessTest, SigintStopsTheRunCleanlyWithExitCode130) {
    // Ctrl+C.
    CliProcess process = StartLongRun(test::WriteTestSystem(Folder(), "60"), Log(), temp_.Path() / "interrupted");

    process.Signal(SIGINT);

    EXPECT_EQ(process.Wait(), kExitInterrupted) << process.Err();
    EXPECT_TRUE(Contains(process.Out(), "The run was interrupted")) << process.Out();
    EXPECT_TRUE(Contains(process.Err(), "press Ctrl+C again")) << process.Err();
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    const auto frames = test::FramesInName(traces.front());
    ASSERT_TRUE(frames) << "the trace is closed: " << traces.front();
    EXPECT_GE(*frames, 1U);
    EXPECT_LT(*frames, 600U);
}

TEST_F(CliProcessTest, SigtermStopsTheRunCleanlyAsWell) {
    // CI job cancellation, timeout and docker stop send SIGTERM.
    CliProcess process = StartLongRun(test::WriteTestSystem(Folder(), "60"), Log(), temp_.Path() / "terminated");

    process.Signal(SIGTERM);

    EXPECT_EQ(process.Wait(), kExitInterrupted) << process.Err();
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_TRUE(test::FramesInName(traces.front())) << traces.front();
}

TEST_F(CliProcessTest, ASecondSigintEndsTheProcessAtOnce) {
    CliProcess process = StartLongRun(test::WriteTestSystem(Folder(), "60"), Log(), temp_.Path() / "twice");

    process.Signal(SIGINT);
    process.Signal(SIGINT);

    EXPECT_EQ(process.Wait(), kExitInterrupted) << process.Err();
    // Whether the first stop finished before the second signal or not, the trace is readable.
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_GE(osi::TraceReader(traces.front(), osi::OsiMessageType::kSensorData).FrameCount(), 1U);
}

TEST_F(CliProcessTest, ACrashInsideAnFmuIsLogged) {
    // The process dies, the log names the node and the FMI call, the trace stays readable.
    const auto ssd = test::WriteTestSystem(Folder(), "1", {RealParameter("crash_at", 0.3)});

    EXPECT_NE(Run(RunArguments(ssd)), kExitSuccess);

    EXPECT_TRUE(Contains(ReadFile(Log()), "sensor: fmi2DoStep at t = 0.2")) << ReadFile(Log());
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_FALSE(test::FramesInName(traces.front()));
    EXPECT_EQ(osi::TraceReader(traces.front(), osi::OsiMessageType::kSensorData).FrameCount(), 2U);
}
#endif

#ifdef VECOSIM_DUMMY_SENSOR_SSD
// The test system with the OSMP example FMUs, compared message by message with the
// reference trace, so that other protobuf versions (another byte encoding) do not matter.
TEST_F(CliProcessTest, TheDummySensorTestSystemMatchesItsReferenceTrace) {
    const auto output = temp_.Path() / "dummy";
    auto arguments = RunArguments(VECOSIM_DUMMY_SENSOR_SSD);
    arguments.insert(arguments.end(), {"--end-time", "2", "--output-dir", output.u8string()});

    ASSERT_EQ(Run(arguments), kExitSuccess) << err_;

    const auto traces = test::Traces(output);
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorData);
    const auto reference_frames = engine::test::ReadRawFrames(VECOSIM_DUMMY_SENSOR_REFERENCE);
    const auto frames = engine::test::ReadRawFrames(traces.front());
    ASSERT_EQ(frames.size(), 20U);
    ASSERT_EQ(frames.size(), reference_frames.size());
    std::size_t detections = 0;
    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
        osi3::SensorData actual;
        osi3::SensorData expected;
        ASSERT_TRUE(actual.ParseFromString(frames[frame]));
        ASSERT_TRUE(expected.ParseFromString(reference_frames[frame]));
        std::string differences;
        // The dummy sensor computes with the C library's math functions, whose last bits differ between platforms (the
        // reference was recorded on Linux).
        google::protobuf::util::DefaultFieldComparator comparator;
        comparator.set_float_comparison(google::protobuf::util::DefaultFieldComparator::APPROXIMATE);
        comparator.SetDefaultFractionAndMargin(kFloatFraction, kFloatMargin);
        google::protobuf::util::MessageDifferencer differencer;
        differencer.set_field_comparator(&comparator);
        differencer.ReportDifferencesToString(&differences);
        EXPECT_TRUE(differencer.Compare(expected, actual)) << "frame " << frame << ": " << differences;
        detections += static_cast<std::size_t>(actual.moving_object_size());
    }
    EXPECT_GT(detections, 0U) << "the dummy sensor detects the objects of the dummy source";

    // The trace plays back.
    osi::TraceReader reader(traces.front(), osi::OsiMessageType::kSensorData);
    ASSERT_EQ(reader.FrameCount(), 20U);
    EXPECT_GT(reader.ReadFrame(10).moving_object_size(), 0);
}
#endif

}  // namespace
}  // namespace vecosim::cli
