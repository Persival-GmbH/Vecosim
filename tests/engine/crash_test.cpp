// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// An FMU that crashes inside fmi2DoStep. The engine runs in a death test's child process; the
// parent then checks what the crash left behind: the log names the node and the FMI call, and the trace written so far
// keeps its incomplete name and is readable. vecosim-cli (B7) will cover the same case as a separate process.

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

#include <gtest/gtest.h>

#include "cosim/simulation.h"
#include "engine/crash_handler.h"
#include "engine/system_runner.h"
#include "engine_test_support.h"
#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"
#include "report/log_file_sink.h"
#include "report/reporter.h"

namespace vecosim::engine {
namespace {

// A fixed folder per build tree: a death test's child may run the test body again (on Windows always), so both
// processes must find the same files.
std::filesystem::path CrashFolder() { return std::filesystem::path(VECOSIM_ENGINE_TEST_OUTPUT_DIR) / "crash"; }

// Runs a source that crashes in its step from 0.2 s to 0.3 s, recorded by a trace writer. Does not return.
void RunCrashingSystem() {
    const std::filesystem::path log = CrashFolder() / "engine.log";
    report::Reporter reporter;
    reporter.AddSink(std::make_shared<report::LogFileSink>(log, std::vector<std::string> {"Vecosim engine crash test"}));
    InstallCrashHandler(log);
    auto system = test::System({test::FmuNode("source", "TestSource", "1/10", {test::RealParameter("crash_at", 0.3), cosim::ParameterValue {"log_every_step", true, false}}),
                                test::TraceWriterNode("writer", CrashFolder() / "out")},
                               {test::Record("source", "OSMPSensorViewOut", "writer")}, "1");
    EngineOptions options;
    options.temporary_directory = CrashFolder() / "tmp";
    SystemRunner runner(std::move(system), options, reporter);
    runner.Load();
    const std::atomic<bool> stop {false};
    static_cast<void>(runner.Run(stop));
}

TEST(CrashTest, ACrashInsideAnFmuIsLoggedAndLeavesAReadableTrace) {
    // Idempotent set-up, see CrashFolder().
    std::error_code error;
    std::filesystem::remove_all(CrashFolder(), error);
    std::filesystem::create_directories(CrashFolder());

    // In a thread of its own: on Windows, GoogleTest catches structured exceptions such as an access violation in the
    // test's thread before they reach the crash handler; in vecosim-cli nothing catches them.
    EXPECT_DEATH(std::thread(RunCrashingSystem).join(), "source: fmi2DoStep at t = 0\\.2");

    const std::string log = test::ReadFile(CrashFolder() / "engine.log");
    EXPECT_NE(log.find("[Error] source: fmi2DoStep at t = 0.2"), std::string::npos) << log;
    // The messages before the crash are in the log as well.
    EXPECT_NE(log.find("[Info] source: [logAll] test: step 2 ends at end_time = 0.2"), std::string::npos) << log;

    const auto traces = test::FilesIn(CrashFolder() / "out");
    ASSERT_EQ(traces.size(), 1U);
    const auto parts = osi::ParseTraceFileName(traces.front().filename().u8string());
    ASSERT_TRUE(parts);
    EXPECT_FALSE(parts->frames) << "the trace keeps its incomplete name";
    const auto type = osi::MessageTypeFromTraceFileName(traces.front());
    ASSERT_EQ(type, osi::OsiMessageType::kSensorView);
    osi::TraceReader reader(traces.front(), *type);
    ASSERT_EQ(reader.FrameCount(), 2U);
    EXPECT_EQ(reader.ReadFrame(1).sensor_view(0).sensor_id().value(), 2U);

    if (!HasFailure()) {
        std::filesystem::remove_all(CrashFolder(), error);
    }
}

TEST(CrashHandlerTest, FormatsTheLineWithAndWithoutContext) {
    std::array<char, kCrashLineCapacity> buffer {};
    const std::size_t length = FormatCrashLine(buffer.data(), buffer.size(), "camera: fmi2DoStep at t = 0.3 s", "signal SIGSEGV, invalid memory access");
    const std::string line(buffer.data(), length);
    EXPECT_EQ(line.rfind("[Error] camera: fmi2DoStep at t = 0.3 s crashed (signal SIGSEGV, invalid memory access). Hint: ", 0), 0U) << line;
    EXPECT_EQ(line.back(), '\n');

    const std::string without(buffer.data(), FormatCrashLine(buffer.data(), buffer.size(), nullptr, nullptr));
    EXPECT_EQ(without.rfind("[Error] Vecosim crashed (unknown cause). Hint: ", 0), 0U) << without;
}

TEST(CrashHandlerTest, TruncatesLongContextsButKeepsTheHint) {
    const std::string context(5000, 'x');
    std::array<char, kCrashLineCapacity> buffer {};
    const std::size_t length = FormatCrashLine(buffer.data(), buffer.size(), context.c_str(), "signal SIGSEGV");
    EXPECT_EQ(length, buffer.size() - 1);
    EXPECT_EQ(buffer.at(length), '\0');
    EXPECT_EQ(buffer.at(length - 1), '\n');
    EXPECT_NE(std::string(buffer.data(), length).find("Hint:"), std::string::npos);

    std::array<char, 8> tiny {};
    EXPECT_EQ(FormatCrashLine(tiny.data(), tiny.size(), "context", "cause"), tiny.size() - 1);
    EXPECT_EQ(FormatCrashLine(tiny.data(), 0, "context", "cause"), 0U);
}

// The folder of the parallel crash test; its own, since CTest may run both crash tests at the same time.
std::filesystem::path ParallelCrashFolder() { return std::filesystem::path(VECOSIM_ENGINE_TEST_OUTPUT_DIR) / "parallel_crash"; }

// Runs two sources in the parallel mode; the second one crashes on its worker thread. Does not return.
void RunCrashingParallelSystem() {
    const std::filesystem::path log = ParallelCrashFolder() / "parallel.log";
    report::Reporter reporter;
    reporter.AddSink(std::make_shared<report::LogFileSink>(log, std::vector<std::string> {"Vecosim engine crash test"}));
    InstallCrashHandler(log);
    auto system = test::System({test::FmuNode("calm", "TestSource", "1/10"), test::FmuNode("crashing", "TestSource", "1/10", {test::RealParameter("crash_at", 0.3)})}, {}, "1");
    system.execution = cosim::ExecutionMode::kParallel;
    EngineOptions options;
    options.temporary_directory = ParallelCrashFolder() / "tmp";
    SystemRunner runner(std::move(system), options, reporter);
    runner.Load();
    const std::atomic<bool> stop {false};
    static_cast<void>(runner.Run(stop));
}

// The crash context is per thread, so a crash on a worker names the FMU that crashed there.
TEST(CrashTest, ACrashOnAWorkerThreadNamesItsFmu) {
    std::error_code error;
    std::filesystem::remove_all(ParallelCrashFolder(), error);
    std::filesystem::create_directories(ParallelCrashFolder());

    EXPECT_DEATH(std::thread(RunCrashingParallelSystem).join(), "crashing: fmi2DoStep at t = 0\\.2");

    const std::string log = test::ReadFile(ParallelCrashFolder() / "parallel.log");
    EXPECT_NE(log.find("[Error] crashing: fmi2DoStep at t = 0.2"), std::string::npos) << log;

    if (!HasFailure()) {
        std::filesystem::remove_all(ParallelCrashFolder(), error);
    }
}

TEST(CrashHandlerTest, EveryThreadHasItsOwnContext) {
    const CrashScope scope("engine");
    const char* other = "unset";
    std::thread([&other] {
        other = CurrentCrashContext();
        const CrashScope worker("worker");
        EXPECT_STREQ(CurrentCrashContext(), "worker");
    }).join();

    EXPECT_EQ(other, nullptr);
    EXPECT_STREQ(CurrentCrashContext(), "engine");
}

TEST(CrashHandlerTest, ScopesNestAndRestoreTheContext) {
    EXPECT_EQ(CurrentCrashContext(), nullptr);
    {
        const CrashScope outer("outer");
        EXPECT_STREQ(CurrentCrashContext(), "outer");
        {
            const CrashScope inner("inner");
            EXPECT_STREQ(CurrentCrashContext(), "inner");
        }
        EXPECT_STREQ(CurrentCrashContext(), "outer");
    }
    EXPECT_EQ(CurrentCrashContext(), nullptr);
}

}  // namespace
}  // namespace vecosim::engine
