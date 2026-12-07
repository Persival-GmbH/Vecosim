// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The GUI's report of an engine crash: the crash line from the engine's stderr or log.

#include "link/crash_report.h"

#include <gtest/gtest.h>

namespace vecosim::link {
namespace {

constexpr const char* kCrashLine = "[Error] sensor: fmi2DoStep at t = 0.2 s crashed (signal SIGSEGV). Hint: The process crashed inside this call. Check the component.\n";

TEST(CrashReportTest, FindsTheCrashLineAmongOtherOutput) {
    const std::string text = std::string("[Info] Loading.\n[Error] sensor: Something else failed.\n") + kCrashLine;

    const auto line = FindCrashLine(text);

    ASSERT_TRUE(line);
    EXPECT_EQ(line->message, "sensor: fmi2DoStep at t = 0.2 s crashed (signal SIGSEGV).");
    EXPECT_EQ(line->hint, "The process crashed inside this call. Check the component.");
}

TEST(CrashReportTest, TakesTheLastCrashLine) {
    const std::string text = std::string("[Error] a: fmi2DoStep at t = 0 s crashed (signal SIGFPE). Hint: x\r\n") + kCrashLine;

    const auto line = FindCrashLine(text);

    ASSERT_TRUE(line);
    EXPECT_EQ(line->message.substr(0, 7), "sensor:");
}

TEST(CrashReportTest, FindsACrashLineWithoutHintOrNewline) {
    const auto line = FindCrashLine("[Error] Vecosim crashed (signal SIGABRT)");

    ASSERT_TRUE(line);
    EXPECT_EQ(line->message, "Vecosim crashed (signal SIGABRT)");
    EXPECT_TRUE(line->hint.empty());
}

TEST(CrashReportTest, FindsNothingWithoutACrashLine) {
    EXPECT_FALSE(FindCrashLine(""));
    EXPECT_FALSE(FindCrashLine("[Error] sensor: The FMU reported an error.\n"));
    EXPECT_FALSE(FindCrashLine("sensor crashed (signal SIGSEGV)\n"));
}

TEST(CrashReportTest, ReportsTheCrashLineAndTheEngineLog) {
    const report::Report report = EngineCrashReport(FindCrashLine(kCrashLine), EngineExit {139, true}, "/logs/vecosim_engine1.log");

    EXPECT_EQ(report.severity, report::Severity::kError);
    EXPECT_EQ(report.source, "engine");
    EXPECT_EQ(report.message, "The engine stopped unexpectedly: sensor: fmi2DoStep at t = 0.2 s crashed (signal SIGSEGV).");
    EXPECT_NE(report.hint.find("Check the component."), std::string::npos);
    EXPECT_NE(report.hint.find("\"/logs/vecosim_engine1.log\""), std::string::npos);
}

TEST(CrashReportTest, ReportsTheExitCodeWithoutCrashLine) {
    const report::Report report = EngineCrashReport(std::nullopt, EngineExit {3, false}, "");

    EXPECT_EQ(report.message, "The engine stopped unexpectedly with the exit code 3.");
    EXPECT_NE(report.hint.find("the log"), std::string::npos);
    EXPECT_FALSE(report.hint.empty());
}

TEST(CrashReportTest, ReportsACrashWithoutCrashLine) {
    const report::Report report = EngineCrashReport(std::nullopt, EngineExit {-1, true}, "/logs/engine.log");

    EXPECT_NE(report.message.find("stopped unexpectedly"), std::string::npos);
    EXPECT_NE(report.hint.find("/logs/engine.log"), std::string::npos);
}

}  // namespace
}  // namespace vecosim::link
