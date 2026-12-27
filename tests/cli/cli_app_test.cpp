// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// vecosim-cli in-process: what goes to stdout, stderr and the
// log file, and the exit codes, with systems of Vecosim's test FMUs. cli_process_test.cpp runs the executable itself.

#include "cli/cli_app.h"

#include <atomic>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "cli/interrupt.h"
#include "cli_test_support.h"
#include "engine/run_directory.h"
#include "osi/trace_reader.h"
#include "support/temp_directory.h"
#include "version.h"

namespace vecosim::cli {
namespace {

using engine::test::ReadFile;
using engine::test::RealParameter;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

class CliAppTest : public ::testing::Test {
   protected:
    int Run(const std::vector<std::string>& arguments) {
        out_.str("");
        err_.str("");
        CliEnvironment environment;
        environment.out = &out_;
        environment.err = &err_;
        environment.stop_requested = &stop_;
        environment.lookup = [this](const char* name) -> const char* {
            const auto found = environment_variables_.find(name);
            return found == environment_variables_.end() ? nullptr : found->second.c_str();
        };
        environment.temporary_directory = Temporary();
        return RunCommandLine(arguments, environment);
    }

    // Runs a system with an explicit log file.
    int RunSystem(const std::filesystem::path& ssd, std::vector<std::string> options = {}) {
        std::vector<std::string> arguments {"run", ssd.u8string(), "--log-file", Log().u8string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        return Run(arguments);
    }

    [[nodiscard]] std::filesystem::path Folder() const { return temp_.Path() / "system"; }

    [[nodiscard]] std::filesystem::path Output() const { return Folder() / "output"; }

    [[nodiscard]] std::filesystem::path Temporary() const { return temp_.Path() / "tmp"; }

    [[nodiscard]] std::filesystem::path Log() const { return temp_.Path() / "run.log"; }

    vecosim::test::TempDirectory temp_;
    std::ostringstream out_;
    std::ostringstream err_;
    std::atomic<bool> stop_ {false};
    std::map<std::string, std::string> environment_variables_;
};

TEST_F(CliAppTest, PrintsHelpAndVersion) {
    EXPECT_EQ(Run({"--help"}), kExitSuccess);
    EXPECT_TRUE(Contains(out_.str(), "Usage: vecosim-cli run <system.ssd>"));

    EXPECT_EQ(Run({"--version"}), kExitSuccess);
    EXPECT_EQ(out_.str(), std::string("vecosim-cli ") + kVersion + "\n");
    EXPECT_TRUE(err_.str().empty());
}

TEST_F(CliAppTest, AUsageErrorGoesToStderrWithAHintAndExitCode2) {
    EXPECT_EQ(Run({"run", "s.ssd", "--pacing", "fast"}), kExitConfigurationError);

    EXPECT_TRUE(out_.str().empty());
    EXPECT_TRUE(Contains(err_.str(), "[Error] command line: The pacing \"fast\" is unknown. Hint: "));
}

TEST_F(CliAppTest, RunsASystemAndReportsToConsoleAndLog) {
    const auto ssd = test::WriteTestSystem(Folder(), "0.5");

    EXPECT_EQ(RunSystem(ssd), kExitSuccess) << err_.str();

    EXPECT_TRUE(err_.str().empty()) << err_.str();
    EXPECT_TRUE(Contains(out_.str(), "[Info] test_system: The run starts at t = 0 s and ends at t = 0.5 s (pacing unlimited, execution sequential).")) << out_.str();
    EXPECT_TRUE(Contains(out_.str(), "[Info] test_system: The run completed.")) << out_.str();
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(test::FramesInName(traces.front()), 5U);

    // Every message is in the log, after the header.
    const std::string log = ReadFile(Log());
    EXPECT_TRUE(Contains(log, std::string("Vecosim version: ") + kVersion));
    EXPECT_TRUE(Contains(log, "Command line: vecosim-cli run "));
    EXPECT_TRUE(Contains(log, "[Info] test_system: The run completed."));
    EXPECT_TRUE(Contains(log, "[Info] writer: Wrote 5 messages to "));
}

TEST_F(CliAppTest, OptionsOverrideTheSystem) {
    const auto ssd = test::WriteTestSystem(Folder(), "10");
    const auto output = temp_.Path() / "elsewhere";

    EXPECT_EQ(RunSystem(ssd, {"--end-time", "0.3", "--output-dir", output.u8string()}), kExitSuccess) << err_.str();

    EXPECT_TRUE(test::Traces(Output()).empty());
    const auto traces = test::Traces(output);
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(test::FramesInName(traces.front()), 3U);
}

TEST_F(CliAppTest, TheExecutionOptionRunsTheSystemInParallel) {
    const auto ssd = test::WriteTestSystem(Folder(), "0.3");

    EXPECT_EQ(RunSystem(ssd, {"--execution", "parallel"}), kExitSuccess) << err_.str();

    EXPECT_TRUE(Contains(out_.str(), "(pacing unlimited, execution parallel).")) << out_.str();
    EXPECT_TRUE(Contains(out_.str(), "[Info] test_system: Nodes that do not depend on each other step in parallel.")) << out_.str();
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(test::FramesInName(traces.front()), 3U);
}

TEST_F(CliAppTest, QuietPrintsOnlyErrorsButLogsEverything) {
    const auto ssd = test::WriteTestSystem(Folder(), "0.2");

    EXPECT_EQ(RunSystem(ssd, {"--quiet"}), kExitSuccess);

    EXPECT_TRUE(out_.str().empty()) << out_.str();
    EXPECT_TRUE(Contains(ReadFile(Log()), "The run completed."));
}

TEST_F(CliAppTest, VerboseSwitchesOnTheDebugLoggingOfTheFmus) {
    const auto ssd = test::WriteTestSystem(Folder(), "0.1");

    EXPECT_EQ(RunSystem(ssd, {"--verbose"}), kExitSuccess);

    EXPECT_TRUE(Contains(out_.str(), "debug logging is on")) << out_.str();
}

TEST_F(CliAppTest, ARunWithoutEndTimeIsRefusedWithExitCode2) {
    const auto ssd = test::WriteTestSystem(Folder(), std::nullopt);

    EXPECT_EQ(RunSystem(ssd), kExitConfigurationError);

    EXPECT_TRUE(Contains(err_.str(), "no end time")) << err_.str();
    EXPECT_TRUE(Contains(err_.str(), "--end-time")) << err_.str();
    EXPECT_TRUE(test::Traces(Output()).empty());

    EXPECT_EQ(RunSystem(ssd, {"--end-time", "0.1"}), kExitSuccess) << err_.str();
}

TEST_F(CliAppTest, ARunKeepsTheTracesOfEarlierRuns) {
    // An earlier run's trace has another timestamp and stays.
    const auto ssd = test::WriteTestSystem(Folder(), "0.2");
    ASSERT_EQ(RunSystem(ssd), kExitSuccess);
    const auto earlier = test::Traces(Output());
    ASSERT_EQ(earlier.size(), 1U);
    std::filesystem::rename(earlier.front(), Output() / ("20000101T000000Z" + earlier.front().filename().u8string().substr(16)));

    EXPECT_EQ(RunSystem(ssd), kExitSuccess) << err_.str();
    EXPECT_EQ(test::Traces(Output()).size(), 2U);
}

TEST_F(CliAppTest, AnFmuErrorGivesExitCode1AndAClosedTrace) {
    const auto ssd = test::WriteTestSystem(Folder(), "1", {RealParameter("error_at", 0.3)});

    EXPECT_EQ(RunSystem(ssd), kExitRunFailed);

    EXPECT_TRUE(Contains(err_.str(), "[Error] test_system: The run failed.")) << err_.str();
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    const auto frames = test::FramesInName(traces.front());
    ASSERT_TRUE(frames) << "the trace is closed";
    const osi::TraceReader reader(traces.front(), osi::OsiMessageType::kSensorData);
    EXPECT_EQ(reader.FrameCount(), *frames);
}

TEST_F(CliAppTest, AStopRequestGivesExitCode130) {
    const auto ssd = test::WriteTestSystem(Folder(), "1");
    stop_ = true;

    EXPECT_EQ(RunSystem(ssd), kExitInterrupted);

    EXPECT_TRUE(Contains(out_.str(), "The run was interrupted")) << out_.str();
    // Stopped before the first step: nothing was recorded, and nothing is left incomplete.
    for (const auto& trace : test::Traces(Output())) {
        EXPECT_TRUE(test::FramesInName(trace)) << trace;
    }
}

TEST_F(CliAppTest, AMissingOrBrokenSystemGivesExitCode2) {
    EXPECT_EQ(RunSystem(temp_.Path() / "missing.ssd"), kExitConfigurationError);
    EXPECT_TRUE(Contains(err_.str(), "The system file cannot be read")) << err_.str();

    std::ofstream(temp_.Path() / "broken.ssd") << "<not an ssd";
    EXPECT_EQ(RunSystem(temp_.Path() / "broken.ssd"), kExitConfigurationError);
    EXPECT_FALSE(err_.str().empty());
}

TEST_F(CliAppTest, WritesTheLogToTheStandardFolder) {
#ifdef _WIN32
    environment_variables_["LOCALAPPDATA"] = temp_.Path().u8string();
    const auto logs = temp_.Path() / "Vecosim" / "logs";
#else
    environment_variables_["XDG_STATE_HOME"] = temp_.Path().u8string();
    const auto logs = temp_.Path() / "vecosim" / "logs";
#endif
    const auto ssd = test::WriteTestSystem(Folder(), "0.1");

    EXPECT_EQ(Run({"run", ssd.u8string()}), kExitSuccess) << err_.str();

    const auto files = engine::test::FilesIn(logs);
    ASSERT_EQ(files.size(), 1U);
    EXPECT_TRUE(Contains(out_.str(), "Log file: " + files.front().u8string())) << out_.str();
    EXPECT_TRUE(Contains(ReadFile(files.front()), "The run completed."));
}

TEST_F(CliAppTest, WarnsWhenNoLogFileCanBeWritten) {
    const auto ssd = test::WriteTestSystem(Folder(), "0.1");

    EXPECT_EQ(Run({"run", ssd.u8string()}), kExitSuccess) << err_.str();

    EXPECT_TRUE(Contains(out_.str(), "[Warning] vecosim-cli: No log file is written")) << out_.str();
}

TEST_F(CliAppTest, RemovesTemporaryFoldersOfDeadRuns) {
    // A folder whose process is gone; the ID is far beyond any real process ID.
    const auto stale = Temporary() / "vecosim-run-123";
    std::filesystem::create_directories(stale / "0_source");
    std::ofstream(stale / engine::kRunDirectoryOwnerFile) << "999999999";
    const auto ssd = test::WriteTestSystem(Folder(), "0.1");

    EXPECT_EQ(RunSystem(ssd), kExitSuccess) << err_.str();

    EXPECT_FALSE(std::filesystem::exists(stale));
    EXPECT_TRUE(Contains(out_.str(), "Removed 1 temporary folder left behind by earlier runs")) << out_.str();
    EXPECT_TRUE(engine::test::FilesIn(Temporary()).empty()) << "the run removes its own folder too";
}

TEST(ExitCodeTest, MapsEveryRunResult) {
    EXPECT_EQ(ExitCodeOf(cosim::RunResult::kCompleted), kExitSuccess);
    EXPECT_EQ(ExitCodeOf(cosim::RunResult::kStoppedByComponent), kExitSuccess);
    EXPECT_EQ(ExitCodeOf(cosim::RunResult::kFailed), kExitRunFailed);
    EXPECT_EQ(ExitCodeOf(cosim::RunResult::kInterrupted), kExitInterrupted);
}

}  // namespace
}  // namespace vecosim::cli
