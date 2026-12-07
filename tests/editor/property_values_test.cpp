// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/property_values.h"

#include <filesystem>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace vecosim::editor {
namespace {

using testing::HasSubstr;

ParameterRow Row(const ssp::ParameterType type, std::string value, const bool modified = false) {
    ParameterRow row;
    row.name = "parameter";
    row.value_type = type;
    row.value = std::move(value);
    row.modified = modified;
    return row;
}

ParameterRow PathRow(std::string value, const bool modified) {
    ParameterRow row = Row(ssp::ParameterType::kString, std::move(value), modified);
    row.is_path = true;
    return row;
}

const std::filesystem::path kBase = std::filesystem::u8path("/systems/demo");
// An absolute path on this platform: on Windows, a path needs a drive letter to be absolute.
const std::string kAbsoluteFolder = std::filesystem::path("/abs").is_absolute() ? "/abs" : "C:/abs";

TEST(CheckStepSizeTest, AcceptsDecimalsFractionsAndEmpty) {
    // seconds as a decimal or a fraction; empty for the FMU's default.
    const StepSizeCheck decimal = CheckStepSize("0.1");
    EXPECT_TRUE(decimal.valid);
    EXPECT_EQ(decimal.rate, "10 Hz");
    EXPECT_TRUE(decimal.problem.empty());
    const StepSizeCheck fraction = CheckStepSize(" 1/30 ");
    EXPECT_TRUE(fraction.valid);
    EXPECT_EQ(fraction.rate, "30 Hz");
    const StepSizeCheck empty = CheckStepSize("");
    EXPECT_TRUE(empty.valid);
    EXPECT_TRUE(empty.rate.empty());
}

TEST(CheckStepSizeTest, RefusesZeroNegativeAndText) {
    for (const char* text : {"0", "-1", "abc", "1/0", "0/5"}) {
        const StepSizeCheck check = CheckStepSize(text);
        EXPECT_FALSE(check.valid) << text;
        EXPECT_FALSE(check.problem.empty()) << text;
        EXPECT_TRUE(check.rate.empty()) << text;
    }
    EXPECT_THAT(CheckStepSize("0").problem, HasSubstr("greater than 0"));
    EXPECT_THAT(CheckStepSize("abc").problem, HasSubstr("\"abc\""));
}

TEST(TimeProblemTest, AcceptsNumbersAndEmpty) {
    EXPECT_FALSE(TimeProblem(""));
    EXPECT_FALSE(TimeProblem("10"));
    EXPECT_FALSE(TimeProblem(" 0.5 "));
    ASSERT_TRUE(TimeProblem("soon"));
    EXPECT_THAT(*TimeProblem("soon"), HasSubstr("not a time"));
}

TEST(TrimmedTest, RemovesSpacesAtBothEnds) {
    EXPECT_EQ(Trimmed("  a b\t\n"), "a b");
    EXPECT_EQ(Trimmed(" \t "), "");
}

TEST(AbsolutePathTest, ResolvesRelativePathsAgainstTheSystemFolder) {
    EXPECT_EQ(AbsolutePath("output", kBase), std::optional<std::string>("/systems/demo/output"));
    EXPECT_EQ(AbsolutePath("../shared/./x.xosc", kBase), std::optional<std::string>("/systems/shared/x.xosc"));
    EXPECT_EQ(AbsolutePath(kAbsoluteFolder + "/x.xosc", kBase), std::optional<std::string>(kAbsoluteFolder + "/x.xosc"));
    EXPECT_EQ(AbsolutePath(kAbsoluteFolder + "/x.xosc", {}), std::optional<std::string>(kAbsoluteFolder + "/x.xosc"));
    EXPECT_FALSE(AbsolutePath("relative", {}));
}

TEST(CommitParameterTextTest, ParsesValuesPerType) {
    const ParameterCommit real = CommitParameterText(Row(ssp::ParameterType::kReal, "1"), " 2.5 ", kBase);
    EXPECT_EQ(real.action, CommitAction::kSet);
    EXPECT_EQ(real.type, ssp::ParameterType::kReal);
    EXPECT_EQ(real.value, "2.5");
    EXPECT_FALSE(real.is_path);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "1"), "1e-3", kBase).value, "1e-3");
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "1"), "x", kBase).action, CommitAction::kInvalid);
    EXPECT_THAT(CommitParameterText(Row(ssp::ParameterType::kReal, "1"), "x", kBase).problem, HasSubstr("not a number"));

    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kInteger, "1"), "3", kBase).action, CommitAction::kSet);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kInteger, "1"), "3.5", kBase).action, CommitAction::kInvalid);
    EXPECT_THAT(CommitParameterText(Row(ssp::ParameterType::kInteger, "1"), "3.5", kBase).problem, HasSubstr("whole number"));

    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kBoolean, "false"), "true", kBase).value, "true");
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kBoolean, "false"), "1", kBase).action, CommitAction::kSet);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kBoolean, "false"), "yes", kBase).action, CommitAction::kInvalid);

    // Strings are taken as typed, spaces included.
    const ParameterCommit text = CommitParameterText(Row(ssp::ParameterType::kString, "a"), " b ", kBase);
    EXPECT_EQ(text.action, CommitAction::kSet);
    EXPECT_EQ(text.value, " b ");
    EXPECT_EQ(text.type, ssp::ParameterType::kString);
}

TEST(CommitParameterTextTest, TheValueThatAppliesAlreadyChangesNothing) {
    // A default confirmed with Enter is not turned into a set value.
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "-1"), "-1", kBase).action, CommitAction::kNone);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "2.5", true), " 2.5", kBase).action, CommitAction::kNone);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kString, "scenario", true), "scenario", kBase).action, CommitAction::kNone);
}

TEST(CommitParameterTextTest, EmptyTextResetsASetNumber) {
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "2.5", true), "", kBase).action, CommitAction::kReset);
    EXPECT_EQ(CommitParameterText(Row(ssp::ParameterType::kReal, "-1"), " ", kBase).action, CommitAction::kNone);
    // An empty String is a value.
    const ParameterCommit empty = CommitParameterText(Row(ssp::ParameterType::kString, "a", true), "", kBase);
    EXPECT_EQ(empty.action, CommitAction::kSet);
    EXPECT_EQ(empty.value, "");
}

TEST(CommitParameterTextTest, PathsAreMadeAbsolute) {
    // a path parameter (suggested by the FMU or marked in the SSD) is kept absolute in memory.
    const ParameterCommit suggested = CommitParameterText(PathRow("scenario.xosc", false), "scenarios/cut-in.xosc", kBase);
    EXPECT_EQ(suggested.action, CommitAction::kSet);
    EXPECT_EQ(suggested.value, "/systems/demo/scenarios/cut-in.xosc");
    EXPECT_TRUE(suggested.is_path);
    EXPECT_EQ(suggested.type, ssp::ParameterType::kString);
    EXPECT_EQ(CommitParameterText(PathRow("/systems/demo/a.xosc", true), "/systems/demo/a.xosc", kBase).action, CommitAction::kNone);
    EXPECT_EQ(CommitParameterText(PathRow("/systems/demo/a.xosc", true), "", kBase).action, CommitAction::kReset);
    // Untitled: a relative path cannot be resolved.
    const ParameterCommit untitled = CommitParameterText(PathRow("a.xosc", false), "b.xosc", {});
    EXPECT_EQ(untitled.action, CommitAction::kInvalid);
    EXPECT_THAT(untitled.problem, HasSubstr("save the system first"));
    EXPECT_EQ(CommitParameterText(PathRow("a.xosc", false), kAbsoluteFolder + "/b.xosc", {}).value, kAbsoluteFolder + "/b.xosc");
}

TEST(IsFolderParameterTest, RecognizesFolderNames) {
    EXPECT_TRUE(IsFolderParameter("output_folder"));
    EXPECT_TRUE(IsFolderParameter("LogDir"));
    EXPECT_TRUE(IsFolderParameter("work_directory"));
    EXPECT_FALSE(IsFolderParameter("scenario_file"));
    EXPECT_FALSE(IsFolderParameter("xosc_path"));
}

}  // namespace
}  // namespace vecosim::editor
