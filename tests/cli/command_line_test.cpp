// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/command_line.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::cli {
namespace {

CommandLine Parsed(const std::vector<std::string>& arguments) {
    const ParseResult result = ParseCommandLine(arguments);
    if (!result.command_line) {
        ADD_FAILURE() << "unexpected error: " << result.error.message;
        return {};
    }
    return *result.command_line;
}

// The usage error for the arguments; every one has a hint.
report::Report Error(const std::vector<std::string>& arguments) {
    const ParseResult result = ParseCommandLine(arguments);
    EXPECT_FALSE(result.command_line);
    EXPECT_EQ(result.error.severity, report::Severity::kError);
    EXPECT_EQ(result.error.source, kCommandLineSource);
    EXPECT_FALSE(result.error.message.empty());
    EXPECT_FALSE(result.error.hint.empty()) << result.error.message;
    return result.error;
}

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

TEST(CommandLineTest, RunWithoutOptionsUsesTheDefaults) {
    const CommandLine command_line = Parsed({"run", "system.ssd"});

    EXPECT_EQ(command_line.command, Command::kRun);
    EXPECT_EQ(command_line.system, std::filesystem::path("system.ssd"));
    EXPECT_FALSE(command_line.end_time);
    EXPECT_FALSE(command_line.pacing);
    EXPECT_FALSE(command_line.output_dir);
    EXPECT_FALSE(command_line.log_file);
    EXPECT_EQ(command_line.verbosity, Verbosity::kNormal);
}

TEST(CommandLineTest, ReadsEveryOption) {
    const CommandLine command_line =
        Parsed({"run", "--end-time", "2.5", "--pacing", "realtime", "--execution", "parallel", "--output-dir", "out dir", "--log-file", "run.log", "--verbose", "systems/a b.ssd"});

    EXPECT_EQ(command_line.system, std::filesystem::path("systems/a b.ssd"));
    EXPECT_EQ(command_line.end_time, cosim::Rational(5, 2));
    EXPECT_EQ(command_line.pacing, cosim::PacingMode::kRealTimeLimited);
    EXPECT_EQ(command_line.execution, cosim::ExecutionMode::kParallel);
    EXPECT_EQ(command_line.output_dir, std::filesystem::path("out dir"));
    EXPECT_EQ(command_line.log_file, std::filesystem::path("run.log"));
    EXPECT_EQ(command_line.verbosity, Verbosity::kVerbose);
}

TEST(CommandLineTest, ValuesMayFollowAnEqualsSign) {
    const CommandLine command_line = Parsed({"run", "s.ssd", "--end-time=1/3", "--pacing=unlimited", "--execution=sequential", "--quiet"});

    EXPECT_EQ(command_line.end_time, cosim::Rational(1, 3));
    EXPECT_EQ(command_line.execution, cosim::ExecutionMode::kSequential);
    EXPECT_EQ(command_line.pacing, cosim::PacingMode::kUnlimited);
    EXPECT_EQ(command_line.verbosity, Verbosity::kQuiet);
}

TEST(CommandLineTest, DoubleDashEndsTheOptions) { EXPECT_EQ(Parsed({"run", "--", "-odd name.ssd"}).system, std::filesystem::path("-odd name.ssd")); }

TEST(CommandLineTest, KeepsUtf8Paths) { EXPECT_EQ(Parsed({"run", "M\xC3\xBCnchen.ssd"}).system.u8string(), "M\xC3\xBCnchen.ssd"); }

TEST(CommandLineTest, HelpWinsAnywhere) {
    EXPECT_EQ(Parsed({"--help"}).command, Command::kHelp);
    EXPECT_EQ(Parsed({"-h"}).command, Command::kHelp);
    EXPECT_EQ(Parsed({"run", "--bogus", "--help"}).command, Command::kHelp);
    EXPECT_EQ(Parsed({"run", "--", "--help"}).command, Command::kRun) << "after --, --help is a file name";
}

TEST(CommandLineTest, Version) {
    EXPECT_EQ(Parsed({"--version"}).command, Command::kVersion);
    EXPECT_TRUE(Contains(Error({"--version", "run"}).message, "--version"));
}

TEST(CommandLineTest, ReportsAMissingOrUnknownCommand) {
    EXPECT_TRUE(Contains(Error({}).message, "No command"));
    EXPECT_TRUE(Contains(Error({"start", "s.ssd"}).message, "\"start\""));
    EXPECT_TRUE(Contains(Error({"s.ssd"}).hint, "vecosim-cli run"));
}

TEST(CommandLineTest, ReportsAMissingOrSecondSystem) {
    EXPECT_TRUE(Contains(Error({"run"}).message, "system"));
    EXPECT_TRUE(Contains(Error({"run", "--end-time", "1"}).message, "system"));
    EXPECT_TRUE(Contains(Error({"run", "a.ssd", "b.ssd"}).message, "\"b.ssd\""));
    EXPECT_TRUE(Contains(Error({"run", ""}).message, "empty"));
}

TEST(CommandLineTest, ReportsUnknownOptions) {
    const report::Report error = Error({"run", "s.ssd", "--endtime", "2"});
    EXPECT_TRUE(Contains(error.message, "\"--endtime\""));
    EXPECT_TRUE(Contains(error.hint, "--end-time"));
}

TEST(CommandLineTest, ReportsMissingAndEmptyValues) {
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--end-time"}).message, "needs a value"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--output-dir", "--"}).message, "needs a value"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--log-file="}).message, "empty"));
}

TEST(CommandLineTest, ReportsInvalidEndTimes) {
    for (const char* text : {"0", "-1", "ten", "1/0", "1e400"}) {
        const report::Report error = Error({"run", "s.ssd", "--end-time", text});
        EXPECT_TRUE(Contains(error.message, "positive number")) << text;
        EXPECT_TRUE(Contains(error.hint, "--end-time 10")) << text;
    }
}

TEST(CommandLineTest, ReportsInvalidPacing) {
    const report::Report error = Error({"run", "s.ssd", "--pacing", "fast"});
    EXPECT_TRUE(Contains(error.message, "\"fast\""));
    EXPECT_TRUE(Contains(error.hint, "realtime"));
    EXPECT_TRUE(Contains(error.hint, "unlimited"));
}

TEST(CommandLineTest, ReportsAnInvalidExecutionMode) {
    const report::Report error = Error({"run", "s.ssd", "--execution", "threads"});
    EXPECT_TRUE(Contains(error.message, "execution mode \"threads\""));
    EXPECT_TRUE(Contains(error.hint, "sequential"));
    EXPECT_TRUE(Contains(error.hint, "parallel"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--execution"}).hint, "--execution parallel"));
    EXPECT_FALSE(Parsed({"run", "s.ssd"}).execution);
}

TEST(CommandLineTest, ReportsContradictionsAndRepeats) {
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--quiet", "--verbose"}).message, "exclude"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--end-time", "1", "--end-time=2"}).message, "more than once"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--quiet=yes"}).message, "takes no value"));
    EXPECT_TRUE(Contains(Error({"run", "s.ssd", "--overwrite"}).message, "is unknown"));
}

TEST(CommandLineTest, HelpTextNamesEveryOptionAndExitCode) {
    const std::string help = HelpText();
    for (const char* part : {"run <system.ssd>", "--end-time", "--pacing", "--execution", "--output-dir", "--log-file", "--quiet", "--verbose", "--version", "130"}) {
        EXPECT_TRUE(Contains(help, part)) << part;
    }
}

TEST(CommandLineTest, ServeReadsTheLinkOptions) {
    // The GUI passes its endpoints and its process ID.
    const CommandLine command_line =
        Parsed({"serve", "system.ssd", "--control", "tcp://127.0.0.1:41234", "--data=tcp://127.0.0.1:41235", "--parent-pid", "4242", "--end-time", "3"});

    EXPECT_EQ(command_line.command, Command::kServe);
    EXPECT_EQ(command_line.system, std::filesystem::path("system.ssd"));
    EXPECT_EQ(command_line.control_endpoint, "tcp://127.0.0.1:41234");
    EXPECT_EQ(command_line.data_endpoint, "tcp://127.0.0.1:41235");
    EXPECT_EQ(command_line.parent_pid, 4242U);
    EXPECT_EQ(command_line.end_time, cosim::Rational(3));
}

TEST(CommandLineTest, ServeNeedsBothLocalEndpoints) {
    EXPECT_TRUE(Contains(Error({"serve", "system.ssd", "--control", "tcp://127.0.0.1:1", "--parent-pid", "1"}).message, "--control, --data and --parent-pid"));
    EXPECT_TRUE(Contains(Error({"serve", "system.ssd", "--control", "tcp://127.0.0.1:1", "--data", "tcp://127.0.0.1:2"}).message, "--parent-pid"));
    for (const char* endpoint :
         {"tcp://10.0.0.1:41234", "tcp://localhost:41234", "tcp://127.0.0.1:", "tcp://127.0.0.1:70000", "tcp://127.0.0.1:0", "ipc:///tmp/x", "tcp://127.0.0.1:12x"}) {
        EXPECT_TRUE(Contains(Error({"serve", "system.ssd", "--control", endpoint, "--data", "tcp://127.0.0.1:2"}).message, "not a local TCP endpoint")) << endpoint;
    }
    EXPECT_TRUE(Contains(Error({"serve", "system.ssd", "--control", "tcp://127.0.0.1:1", "--data", "tcp://127.0.0.1:2", "--parent-pid", "-1"}).message, "not a positive"));
    EXPECT_TRUE(Contains(Error({"run", "system.ssd", "--control", "tcp://127.0.0.1:1"}).message, "is unknown")) << "run has no link options";
}

TEST(CommandLineTest, TheHelpMentionsServe) { EXPECT_TRUE(Contains(HelpText(), "vecosim-cli serve <system.ssd>")); }

}  // namespace
}  // namespace vecosim::cli
