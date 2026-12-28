// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Engine tests with Vecosim's OSMP test FMUs: systems of TestSource, TestSensor, TestTraffic and
// TestLoopSource run through SystemRunner, and the execution order, hold-last-value, end conditions and error handling
// are read back from the traces their trace writers record.

#include "engine/system_runner.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include "osi_trafficupdate.pb.h"
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "cosim/run_settings.h"
#include "cosim/simulation.h"
#include "engine_test_support.h"
#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::engine {
namespace {

using test::Connect;
using test::FilesIn;
using test::FmuNode;
using test::RealParameter;
using test::Record;
using test::System;
using test::TraceWriterNode;

constexpr double kTolerance = 1e-9;

double Seconds(const osi3::Timestamp& timestamp) { return static_cast<double>(timestamp.seconds()) + static_cast<double>(timestamp.nanos()) * 1e-9; }

class SystemRunnerTest : public ::testing::Test {
   protected:
    void TearDown() override {
        if (HasFailure()) {
            for (const report::Report& report : collecting_.sink->Reports()) {
                std::cout << report::ToString(report.severity) << " " << report.source << ": " << report.message << " Hint: " << report.hint << '\n';
            }
        }
    }

    [[nodiscard]] std::filesystem::path Output() const { return temp_.Path() / "out"; }

    [[nodiscard]] std::filesystem::path Temporary() const { return temp_.Path() / "tmp"; }

    [[nodiscard]] EngineOptions Options() const {
        EngineOptions options;
        options.temporary_directory = Temporary();
        return options;
    }

    cosim::RunResult Run(cosim::SystemModel system, EngineOptions options) {
        SystemRunner runner(std::move(system), std::move(options), collecting_.reporter);
        runner.Load();
        const std::atomic<bool> stop {false};
        const cosim::RunResult result = runner.Run(stop);
        trace_paths_ = runner.TracePaths();
        return result;
    }

    cosim::RunResult Run(cosim::SystemModel system) { return Run(std::move(system), Options()); }

    // The trace a writer recorded, by the writer's (default) custom name "<writer>_<producer>".
    [[nodiscard]] std::filesystem::path Trace(const std::string& custom) const {
        for (const std::filesystem::path& path : FilesIn(Output())) {
            const auto parts = osi::ParseTraceFileName(path.filename().u8string());
            if (parts && parts->custom == custom) {
                return path;
            }
        }
        ADD_FAILURE() << "no trace " << custom;
        return {};
    }

    [[nodiscard]] static std::vector<osi3::SensorData> Frames(const std::filesystem::path& trace) {
        const auto type = osi::MessageTypeFromTraceFileName(trace);
        if (!type) {
            ADD_FAILURE() << "no message type in " << trace;
            return {};
        }
        osi::TraceReader reader(trace, *type);
        std::vector<osi3::SensorData> frames;
        for (std::size_t frame = 0; frame < reader.FrameCount(); ++frame) {
            frames.push_back(reader.ReadFrame(frame));
        }
        return frames;
    }

    [[nodiscard]] std::size_t Count(const report::Severity severity) const { return collecting_.sink->Count(severity); }

    [[nodiscard]] bool Reported(const report::Severity severity, const std::string& source, const std::string& text) const {
        const auto reports = collecting_.sink->Reports();
        return std::any_of(reports.begin(), reports.end(),
                           [&](const report::Report& report) { return report.severity == severity && report.source == source && report.message.find(text) != std::string::npos; });
    }

    void ExpectEveryReportHasAHint(const report::Severity severity) const {
        for (const report::Report& report : collecting_.sink->Reports()) {
            if (report.severity == severity) {
                EXPECT_FALSE(report.hint.empty()) << report.message;
            }
        }
    }

    // No FMU folder may remain after a run, whatever happened.
    void ExpectNoTemporaryFolders() const { EXPECT_TRUE(FilesIn(Temporary()).empty()); }

    vecosim::test::TempDirectory temp_;
    vecosim::test::CollectingReporter collecting_;
    std::vector<std::filesystem::path> trace_paths_;
};

// A source and a sensor at the given rates; the sensor's output is recorded.
cosim::SystemModel SourceAndSensor(const std::string& source_step, const std::string& sensor_step, const std::filesystem::path& output, const std::string& stop_time) {
    return System({FmuNode("source", "TestSource", source_step), FmuNode("sensor", "TestSensor", sensor_step), TraceWriterNode("writer", output)},
                  {Connect("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"), Record("sensor", "OSMPSensorDataOut", "writer")}, stop_time);
}

TEST_F(SystemRunnerTest, AFastConsumerHoldsTheLastValueOfASlowProducer) {
    // Source at 10 Hz, sensor at 30 Hz; base clock 1/30 s.
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/30", Output(), "1")), cosim::RunResult::kCompleted);

    const auto frames = Frames(Trace("writer_sensor"));
    ASSERT_EQ(frames.size(), 30U);
    for (std::size_t k = 0; k < frames.size(); ++k) {
        SCOPED_TRACE("sensor step " + std::to_string(k));
        EXPECT_NEAR(Seconds(frames[k].timestamp()), static_cast<double>(k + 1) / 30.0, kTolerance);
        // The source steps first in the tick it shares with the sensor, then its message is held for two more ticks.
        ASSERT_EQ(frames[k].sensor_view_size(), 1);
        const std::size_t source_step = k / 3;
        EXPECT_EQ(frames[k].sensor_view(0).sensor_id().value(), source_step + 1);
        EXPECT_NEAR(Seconds(frames[k].sensor_view(0).timestamp()), static_cast<double>(source_step + 1) / 10.0, kTolerance);
    }
    EXPECT_EQ(Count(report::Severity::kWarning), 0U);
    EXPECT_EQ(Count(report::Severity::kError), 0U);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, ASlowConsumerReceivesTheMessageOfTheSameTick) {
    // Producers step before consumers within a tick.
    ASSERT_EQ(Run(SourceAndSensor("1/30", "1/10", Output(), "1")), cosim::RunResult::kCompleted);

    const auto frames = Frames(Trace("writer_sensor"));
    ASSERT_EQ(frames.size(), 10U);
    for (std::size_t j = 0; j < frames.size(); ++j) {
        SCOPED_TRACE("sensor step " + std::to_string(j));
        ASSERT_EQ(frames[j].sensor_view_size(), 1);
        EXPECT_EQ(frames[j].sensor_view(0).sensor_id().value(), 3 * j + 1);
        EXPECT_NEAR(Seconds(frames[j].sensor_view(0).timestamp()), static_cast<double>(j) / 10.0 + 1.0 / 30.0, kTolerance);
    }
}

TEST_F(SystemRunnerTest, AnUnconnectedInputStaysEmpty) {
    // No producer, no message; the open input is reported.
    const auto system = System({FmuNode("sensor", "TestSensor", "1/10"), TraceWriterNode("writer", Output())}, {Record("sensor", "OSMPSensorDataOut", "writer")}, "0.5");

    ASSERT_EQ(Run(system), cosim::RunResult::kCompleted);

    const auto frames = Frames(Trace("writer_sensor"));
    ASSERT_EQ(frames.size(), 5U);
    for (const auto& frame : frames) {
        EXPECT_EQ(frame.sensor_view_size(), 0);
    }
    EXPECT_TRUE(Reported(report::Severity::kWarning, "sensor", "OSMPSensorViewIn is not connected"));
    ExpectEveryReportHasAHint(report::Severity::kWarning);
}

TEST_F(SystemRunnerTest, TheFirstFinishedFmuEndsTheRunByDefault) {
    // End type First component.
    auto system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.nodes[0].parameters.push_back(RealParameter("finish_at", 0.5));
    system.nodes.push_back(TraceWriterNode("source_writer", Output()));
    system.connections.push_back(Record("source", "OSMPSensorViewOut", "source_writer"));

    ASSERT_EQ(Run(system), cosim::RunResult::kStoppedByComponent);

    // The source's last message (of the finishing step) is still delivered, then the tick completes.
    EXPECT_EQ(Frames(Trace("source_writer_source")).size(), 5U);
    EXPECT_EQ(Frames(Trace("writer_sensor")).size(), 5U);
    EXPECT_TRUE(Reported(report::Severity::kInfo, "source", "has finished"));
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, WithEndTypeEndTimeTheOthersGoOnAndHoldTheFinishedOutput) {
    // End type End time; the finished source's last message is held.
    auto system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.nodes[0].parameters.push_back(RealParameter("finish_at", 0.5));
    EngineOptions options = Options();
    options.overrides.end_type = cosim::EndType::kEndTime;

    ASSERT_EQ(Run(system, options), cosim::RunResult::kCompleted);

    const auto frames = Frames(Trace("writer_sensor"));
    ASSERT_EQ(frames.size(), 10U);
    for (std::size_t k = 0; k < frames.size(); ++k) {
        ASSERT_EQ(frames[k].sensor_view_size(), 1);
        EXPECT_EQ(frames[k].sensor_view(0).sensor_id().value(), std::min<std::size_t>(k + 1, 5)) << "sensor step " << k;
    }
}

TEST_F(SystemRunnerTest, ACycleIsBrokenAtADeterministicConnection) {
    // The loop source comes first in element order, so the connection back to it is delayed: in each step it
    // receives the traffic update of the previous step.
    const auto system = System(
        {FmuNode("loop", "TestLoopSource", "1/10"), FmuNode("traffic", "TestTraffic", "1/10"), TraceWriterNode("writer", Output()), TraceWriterNode("traffic_writer", Output())},
        {Connect("loop", "OSMPSensorViewOut", "traffic", "OSMPSensorViewIn"), Connect("traffic", "OSMPTrafficUpdateOut", "loop", "OSMPTrafficUpdateIn"),
         Record("loop", "OSMPSensorViewOut", "writer"), Record("traffic", "OSMPTrafficUpdateOut", "traffic_writer")},
        "1");

    ASSERT_EQ(Run(system), cosim::RunResult::kCompleted);

    const auto views = Frames(Trace("writer_loop"));
    ASSERT_EQ(views.size(), 10U);
    EXPECT_FALSE(views[0].sensor_view(0).has_global_ground_truth());
    for (std::size_t j = 1; j < views.size(); ++j) {
        EXPECT_NEAR(Seconds(views[j].sensor_view(0).global_ground_truth().timestamp()), static_cast<double>(j) / 10.0, kTolerance) << "loop step " << j;
    }
    const std::filesystem::path traffic_trace = Trace("traffic_writer_traffic");
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traffic_trace), osi::OsiMessageType::kTrafficUpdate);
    const auto updates = test::ReadRawFrames(traffic_trace);
    ASSERT_EQ(updates.size(), 10U);
    osi3::TrafficUpdate update;
    ASSERT_TRUE(update.ParseFromString(updates.back()));
    EXPECT_NEAR(Seconds(update.timestamp()), 1.0, kTolerance);
    EXPECT_TRUE(Reported(report::Severity::kInfo, "loop", "traffic.OSMPTrafficUpdateOut -> loop.OSMPTrafficUpdateIn closes a cycle"));
}

TEST_F(SystemRunnerTest, AnFmuErrorStopsTheRunCleanly) {
    // The run stops, every FMU is freed, and the traces are closed with their frame count.
    auto system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.nodes[0].parameters.push_back(RealParameter("error_at", 0.3));
    system.nodes.push_back(TraceWriterNode("source_writer", Output()));
    system.connections.push_back(Record("source", "OSMPSensorViewOut", "source_writer"));

    ASSERT_EQ(Run(system), cosim::RunResult::kFailed);

    const std::filesystem::path trace = Trace("source_writer_source");
    const auto parts = osi::ParseTraceFileName(trace.filename().u8string());
    ASSERT_TRUE(parts);
    EXPECT_EQ(parts->frames, 2U);
    EXPECT_EQ(Frames(trace).size(), 2U);
    EXPECT_EQ(Frames(Trace("writer_sensor")).size(), 2U);
    EXPECT_TRUE(Reported(report::Severity::kError, "source", "fmi2DoStep at t = 0.2 s returned fmi2Error"));
    ExpectEveryReportHasAHint(report::Severity::kError);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, AFatalFmuStopsTheRunAndLeavesNoTemporaryFolder) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.nodes[0].parameters.push_back(RealParameter("fatal_at", 0.2));

    ASSERT_EQ(Run(system), cosim::RunResult::kFailed);

    EXPECT_EQ(Frames(Trace("writer_sensor")).size(), 1U);
#ifdef _WIN32
    // The library of an FMU that failed fatally stays loaded (fmi::Fmu::Shutdown()), and Windows keeps a loaded library
    // from being deleted: the folder stays, and a Warning says so.
    const auto reports = collecting_.sink->Reports();
    EXPECT_TRUE(std::any_of(reports.begin(), reports.end(), [](const report::Report& report) {
        return report.severity == report::Severity::kWarning && report.message.find("The temporary folder of the run cannot be removed") != std::string::npos;
    }));
#else
    ExpectNoTemporaryFolders();
#endif
}

TEST_F(SystemRunnerTest, TraceFilesFollowTheNamingConvention) {
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/10", Output(), "1")), cosim::RunResult::kCompleted);

    ASSERT_EQ(trace_paths_.size(), 1U);
    const std::filesystem::path trace = trace_paths_.front();
    EXPECT_EQ(trace.parent_path(), Output());
    const auto parts = osi::ParseTraceFileName(trace.filename().u8string());
    ASSERT_TRUE(parts);
    EXPECT_EQ(parts->type, osi::OsiMessageType::kSensorData);
    EXPECT_EQ(parts->osi_version, "380");
    EXPECT_EQ(parts->protobuf_version, osi::VersionDigits(osi::ProtobufVersion()));
    EXPECT_EQ(parts->frames, 10U);
    EXPECT_EQ(parts->custom, "writer_sensor");
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(trace), osi::OsiMessageType::kSensorData);
}

TEST_F(SystemRunnerTest, TheWriterNameAndTheOutputDirectoryCanBeSet) {
    // --output-dir overrides every writer's folder.
    auto system = SourceAndSensor("1/10", "1/10", temp_.Path() / "configured", "0.2");
    system.nodes[2].parameters.push_back(cosim::ParameterValue {"name", std::string("camera run"), false});
    EngineOptions options = Options();
    options.output_directory = Output();

    ASSERT_EQ(Run(system, options), cosim::RunResult::kCompleted);

    EXPECT_FALSE(std::filesystem::exists(temp_.Path() / "configured"));
    EXPECT_EQ(Frames(Trace("camera-run")).size(), 2U);
}

TEST_F(SystemRunnerTest, TwoRunsGiveByteIdenticalTraces) {
    // Only the timestamp in the name differs between runs.
    const auto first = temp_.Path() / "first";
    const auto second = temp_.Path() / "second";
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/30", first, "1")), cosim::RunResult::kCompleted);
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/30", second, "1")), cosim::RunResult::kCompleted);

    const auto first_files = FilesIn(first);
    const auto second_files = FilesIn(second);
    ASSERT_EQ(first_files.size(), 1U);
    ASSERT_EQ(second_files.size(), 1U);
    const std::string bytes = test::ReadFile(first_files.front());
    EXPECT_FALSE(bytes.empty());
    EXPECT_EQ(bytes, test::ReadFile(second_files.front()));
}

TEST_F(SystemRunnerTest, ARunKeepsTheTracesOfEarlierRuns) {
    // An earlier run's trace (another timestamp) is neither an error nor replaced.
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/10", Output(), "0.2")), cosim::RunResult::kCompleted);
    const auto earlier = FilesIn(Output());
    ASSERT_EQ(earlier.size(), 1U);
    const std::filesystem::path renamed = Output() / ("20000101T000000Z" + earlier.front().filename().u8string().substr(16));
    std::filesystem::rename(earlier.front(), renamed);

    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/10", Output(), "0.3")), cosim::RunResult::kCompleted);
    EXPECT_FALSE(Reported(report::Severity::kError, "writer", "exists already"));
    const auto files = FilesIn(Output());
    ASSERT_EQ(files.size(), 2U);
    EXPECT_EQ(Frames(renamed).size(), 2U);
}

TEST_F(SystemRunnerTest, LoadReportsEveryProblemBeforeRunning) {
    // All problems with hints, nothing runs, nothing stays behind.
    // An FMU with a problem is not connected, so the connection errors come from a node without problems.
    auto system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.nodes[0].parameters.push_back(RealParameter("no_such_parameter", 1.0));
    system.nodes[1].parameters.push_back(cosim::ParameterValue {"error_at", std::string("text"), false});
    system.nodes.push_back(FmuNode("missing", "NoSuchFmu", "1/10"));
    system.nodes.push_back(FmuNode("other", "TestSensor", "1/10"));
    system.connections.push_back(Connect("other", "OSMPNoSuchOut", "writer", "OSMPIn"));
    system.connections.push_back(Connect("missing", "OSMPSensorViewOut", "other", "OSMPSensorViewIn"));
    SystemRunner runner(std::move(system), Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_TRUE(Reported(report::Severity::kError, "source", "no_such_parameter"));
    EXPECT_TRUE(Reported(report::Severity::kError, "sensor", "error_at"));
    EXPECT_TRUE(Reported(report::Severity::kError, "other", "OSMPNoSuchOut"));
    EXPECT_TRUE(Reported(report::Severity::kError, test::TestFmu("NoSuchFmu").u8string(), "cannot be opened"));
    EXPECT_TRUE(Reported(report::Severity::kError, "test_system", "The system cannot run: 4 errors"));
    EXPECT_EQ(Count(report::Severity::kError), 5U);
    ExpectEveryReportHasAHint(report::Severity::kError);
    EXPECT_FALSE(std::filesystem::exists(Output()));
    ExpectNoTemporaryFolders();
    const std::atomic<bool> stop {false};
    EXPECT_THROW(runner.Run(stop), std::logic_error);
}

TEST_F(SystemRunnerTest, AnFmuThatCanBeInstantiatedOnlyOnceIsRefusedTwice) {
    const auto twice = System({FmuNode("first", "TestSourceOncePerProcess", "1/10"), FmuNode("second", "TestSourceOncePerProcess", "1/10")}, {}, "1");
    {
        SystemRunner runner(twice, Options(), collecting_.reporter);
        EXPECT_THROW(runner.Load(), cosim::ConfigurationError);
    }
    EXPECT_TRUE(Reported(report::Severity::kError, "first", "once per process"));
    ExpectNoTemporaryFolders();

    const auto once = System({FmuNode("first", "TestSourceOncePerProcess", "1/10")}, {}, "0.3");
    EXPECT_EQ(Run(once), cosim::RunResult::kCompleted);
}

TEST_F(SystemRunnerTest, VisualizersAreSkippedInHeadlessRuns) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "0.3");
    cosim::NodeModel visualizer;
    visualizer.name = "view";
    visualizer.kind = cosim::NodeKind::kVisualizer;
    system.nodes.push_back(visualizer);
    system.connections.push_back(Connect("sensor", "OSMPSensorDataOut", "view", "OSMPIn[1]"));

    ASSERT_EQ(Run(system), cosim::RunResult::kCompleted);

    EXPECT_TRUE(Reported(report::Severity::kInfo, "view", "headless"));
    EXPECT_EQ(Frames(Trace("writer_sensor")).size(), 3U);
}

TEST_F(SystemRunnerTest, ATraceWriterWithoutInputIsSkipped) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "0.3");
    system.nodes.push_back(TraceWriterNode("idle", Output()));

    ASSERT_EQ(Run(system), cosim::RunResult::kCompleted);

    EXPECT_TRUE(Reported(report::Severity::kWarning, "idle", "records nothing"));
    EXPECT_EQ(FilesIn(Output()).size(), 1U);
}

TEST_F(SystemRunnerTest, TwoTraceWritersMayNotShareAFileName) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "0.3");
    system.nodes[2].parameters.push_back(cosim::ParameterValue {"name", std::string("same"), false});
    system.nodes.push_back(TraceWriterNode("second", Output()));
    system.nodes.back().parameters.push_back(cosim::ParameterValue {"name", std::string("same"), false});
    system.connections.push_back(Record("sensor", "OSMPSensorDataOut", "second"));
    SystemRunner runner(std::move(system), Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_TRUE(Reported(report::Severity::kError, "second", "Another trace writer"));
    EXPECT_TRUE(Reported(report::Severity::kError, "test_system", "The system cannot run: 1 error"));
}

TEST_F(SystemRunnerTest, ATraceWriterNeedsAnOutputFolder) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "0.3");
    system.nodes[2].parameters.clear();
    SystemRunner runner(std::move(system), Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_TRUE(Reported(report::Severity::kError, "writer", "no output folder"));
}

TEST_F(SystemRunnerTest, ATraceWriterWithAnUnknownFormatIsReported) {
    auto system = SourceAndSensor("1/10", "1/10", Output(), "0.3");
    system.nodes[2].parameters.push_back(cosim::ParameterValue {std::string(ssp::kTraceWriterFormat), "txth", false});
    SystemRunner runner(std::move(system), Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_TRUE(Reported(report::Severity::kError, "writer", "unknown format \"txth\""));
}

TEST_F(SystemRunnerTest, AnInvalidPlanIsReportedByLoad) {
    // A SensorView output cannot feed a TrafficUpdate input (message types differ).
    const auto system =
        System({FmuNode("source", "TestSource", "1/10"), FmuNode("loop", "TestLoopSource", "1/10")}, {Connect("source", "OSMPSensorViewOut", "loop", "OSMPTrafficUpdateIn")}, "1");
    SystemRunner runner(system, Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_GE(Count(report::Severity::kError), 1U);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, RunsOnlyOnTheThreadThatLoaded) {
    SystemRunner runner(SourceAndSensor("1/10", "1/10", Output(), "0.3"), Options(), collecting_.reporter);
    runner.Load();
    const std::atomic<bool> stop {false};
    bool refused = false;
    std::thread other([&] {
        try {
            static_cast<void>(runner.Run(stop));
        } catch (const std::logic_error&) {
            refused = true;
        }
    });
    other.join();
    EXPECT_TRUE(refused);
    EXPECT_EQ(runner.Run(stop), cosim::RunResult::kCompleted);
    EXPECT_THROW(runner.Load(), std::logic_error);
}

TEST_F(SystemRunnerTest, AStopRequestInterruptsTheRun) {
    // The stop flag is honored before the first node call; the traces are still closed.
    SystemRunner runner(SourceAndSensor("1/10", "1/10", Output(), "1"), Options(), collecting_.reporter);
    runner.Load();
    const std::atomic<bool> stop {true};

    EXPECT_EQ(runner.Run(stop), cosim::RunResult::kInterrupted);

    ASSERT_EQ(runner.TracePaths().size(), 1U);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, AHeadlessRunWithoutEndTimeIsRefused) {
    // Nothing is loaded, and the hint names both ways to set an end time.
    cosim::SystemModel system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.stop_time.reset();
    SystemRunner runner(std::move(system), Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);

    EXPECT_TRUE(Reported(report::Severity::kError, "test_system", "no end time"));
    ExpectEveryReportHasAHint(report::Severity::kError);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, AnEndTimeFromTheCommandLineIsEnoughForAHeadlessRun) {
    cosim::SystemModel system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.stop_time.reset();
    EngineOptions options = Options();
    options.overrides.stop_time = test::Step("0.2");

    EXPECT_EQ(Run(std::move(system), options), cosim::RunResult::kCompleted);
    EXPECT_EQ(Frames(Trace("writer_sensor")).size(), 2U);
}

TEST_F(SystemRunnerTest, ARunWithAGuiNeedsNoEndTime) {
    cosim::SystemModel system = SourceAndSensor("1/10", "1/10", Output(), "1");
    system.stop_time.reset();
    EngineOptions options = Options();
    options.headless = false;
    SystemRunner runner(std::move(system), options, collecting_.reporter);

    EXPECT_NO_THROW(runner.Load());
}

TEST_F(SystemRunnerTest, DebugLoggingOfTheFmusCanBeSwitchedOn) {
    EngineOptions options = Options();
    options.fmu_debug_logging = true;
    ASSERT_EQ(Run(SourceAndSensor("1/10", "1/10", Output(), "0.1"), options), cosim::RunResult::kCompleted);
    EXPECT_TRUE(Reported(report::Severity::kInfo, "source", "debug logging is on"));

    vecosim::test::CollectingReporter quiet;
    SystemRunner runner(SourceAndSensor("1/10", "1/10", temp_.Path() / "quiet", "0.1"), Options(), quiet.reporter);
    runner.Load();
    const std::atomic<bool> stop {false};
    ASSERT_EQ(runner.Run(stop), cosim::RunResult::kCompleted);
    for (const report::Report& report : quiet.sink->Reports()) {
        EXPECT_EQ(report.message.find("debug logging is on"), std::string::npos);
    }
}

// A source at 100 Hz with two sensors at 20 Hz and 10 Hz on its output: the sensors fire on the same ticks and do not
// depend on each other. Every output is recorded.
cosim::SystemModel SourceWithTwoSensors(const std::filesystem::path& output, const cosim::ExecutionMode execution) {
    auto system =
        System({FmuNode("source", "TestSource", "1/100"), FmuNode("sensor_a", "TestSensor", "1/20"), FmuNode("sensor_b", "TestSensor", "1/10"),
                TraceWriterNode("source_writer", output), TraceWriterNode("a_writer", output), TraceWriterNode("b_writer", output)},
               {Connect("source", "OSMPSensorViewOut", "sensor_a", "OSMPSensorViewIn"), Connect("source", "OSMPSensorViewOut", "sensor_b", "OSMPSensorViewIn"),
                Record("source", "OSMPSensorViewOut", "source_writer"), Record("sensor_a", "OSMPSensorDataOut", "a_writer"), Record("sensor_b", "OSMPSensorDataOut", "b_writer")},
               "1");
    system.execution = execution;
    return system;
}

TEST_F(SystemRunnerTest, ParallelAndSequentialRunsGiveByteIdenticalTraces) {
    const auto sequential = temp_.Path() / "sequential";
    const auto parallel = temp_.Path() / "parallel";
    ASSERT_EQ(Run(SourceWithTwoSensors(sequential, cosim::ExecutionMode::kSequential)), cosim::RunResult::kCompleted);
    ASSERT_EQ(Run(SourceWithTwoSensors(parallel, cosim::ExecutionMode::kParallel)), cosim::RunResult::kCompleted);

    // Within one folder the names differ only after the shared timestamp, so both lists are in the same order.
    const auto sequential_files = FilesIn(sequential);
    const auto parallel_files = FilesIn(parallel);
    ASSERT_EQ(sequential_files.size(), 3U);
    ASSERT_EQ(parallel_files.size(), 3U);
    for (std::size_t file = 0; file < sequential_files.size(); ++file) {
        const auto sequential_name = osi::ParseTraceFileName(sequential_files[file].filename().u8string());
        const auto parallel_name = osi::ParseTraceFileName(parallel_files[file].filename().u8string());
        ASSERT_TRUE(sequential_name && parallel_name);
        EXPECT_EQ(parallel_name->custom, sequential_name->custom);
        EXPECT_EQ(parallel_name->frames, sequential_name->frames);
        const std::string bytes = test::ReadFile(sequential_files[file]);
        EXPECT_FALSE(bytes.empty());
        EXPECT_EQ(test::ReadFile(parallel_files[file]), bytes) << sequential_name->custom;
        if (parallel_name->custom == "a_writer_sensor_a") {
            EXPECT_EQ(Frames(parallel_files[file]).size(), 20U);
        } else if (parallel_name->custom == "b_writer_sensor_b") {
            EXPECT_EQ(Frames(parallel_files[file]).size(), 10U);
        }
    }
    EXPECT_TRUE(Reported(report::Severity::kInfo, "test_system", "step in parallel"));
}

TEST_F(SystemRunnerTest, AnFmuErrorInTheParallelModeStopsTheRunCleanly) {
    auto system = SourceWithTwoSensors(Output(), cosim::ExecutionMode::kParallel);
    system.nodes[1].parameters.push_back(RealParameter("error_at", 0.15));

    ASSERT_EQ(Run(system), cosim::RunResult::kFailed);

    // sensor_a fails in its step at 0.1 s; sensor_b has stepped at 0.1 s at the same time.
    EXPECT_TRUE(Reported(report::Severity::kError, "sensor_a", "fmi2DoStep at t = 0.1 s returned fmi2Error"));
    EXPECT_EQ(Frames(Trace("a_writer_sensor_a")).size(), 2U);
    EXPECT_EQ(Frames(Trace("b_writer_sensor_b")).size(), 2U);
    ExpectEveryReportHasAHint(report::Severity::kError);
    ExpectNoTemporaryFolders();
}

TEST_F(SystemRunnerTest, AFatalFmuInTheParallelModeStopsTheRun) {
    auto system = SourceWithTwoSensors(Output(), cosim::ExecutionMode::kParallel);
    system.nodes[2].parameters.push_back(RealParameter("fatal_at", 0.2));

    ASSERT_EQ(Run(system), cosim::RunResult::kFailed);

    EXPECT_TRUE(Reported(report::Severity::kError, "sensor_b", "fmi2Fatal"));
    EXPECT_EQ(Frames(Trace("b_writer_sensor_b")).size(), 1U);
}

TEST_F(SystemRunnerTest, AnExcludedFmuIsSteppedAloneWithTheSameResults) {
    const auto sequential = temp_.Path() / "sequential";
    ASSERT_EQ(Run(SourceWithTwoSensors(sequential, cosim::ExecutionMode::kSequential)), cosim::RunResult::kCompleted);
    auto system = SourceWithTwoSensors(Output(), cosim::ExecutionMode::kParallel);
    system.nodes[2].exclude_from_parallel = true;

    ASSERT_EQ(Run(system), cosim::RunResult::kCompleted);

    EXPECT_TRUE(Reported(report::Severity::kInfo, "test_system", "Stepped alone: sensor_b."));
    const auto expected = FilesIn(sequential);
    const auto actual = FilesIn(Output());
    ASSERT_EQ(actual.size(), expected.size());
    for (std::size_t file = 0; file < expected.size(); ++file) {
        EXPECT_EQ(test::ReadFile(actual[file]), test::ReadFile(expected[file])) << actual[file];
    }
}

TEST_F(SystemRunnerTest, TheOncePerProcessCheckAlsoHoldsInTheParallelMode) {
    auto twice = System({FmuNode("first", "TestSourceOncePerProcess", "1/10"), FmuNode("second", "TestSourceOncePerProcess", "1/10")}, {}, "1");
    twice.execution = cosim::ExecutionMode::kParallel;
    {
        SystemRunner runner(twice, Options(), collecting_.reporter);
        EXPECT_THROW(runner.Load(), cosim::ConfigurationError);
    }
    EXPECT_TRUE(Reported(report::Severity::kError, "first", "once per process"));
    ExpectNoTemporaryFolders();
}

TEST(SanitizeFolderNameTest, KeepsSafeCharactersOnly) {
    EXPECT_EQ(SanitizeFolderName("camera-1_front"), "camera-1_front");
    EXPECT_EQ(SanitizeFolderName("../a b/\xC3\xA4"), "___a_b___");
    EXPECT_EQ(SanitizeFolderName(""), "node");
}

}  // namespace
}  // namespace vecosim::engine
