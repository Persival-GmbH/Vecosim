// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/system_model.h"

#include <optional>

#include <gtest/gtest.h>

namespace vecosim::cosim {
namespace {

// Configured step size, else the FMU's DefaultExperiment stepSize, else 100 ms.
TEST(SystemModelTest, ResolvesThePeriod) {
    EXPECT_EQ(ResolvePeriod(Rational(1, 30), Rational(1, 50)), Rational(1, 30));
    EXPECT_EQ(ResolvePeriod(std::nullopt, Rational(1, 50)), Rational(1, 50));
    EXPECT_EQ(ResolvePeriod(std::nullopt, std::nullopt), Rational(1, 10));
    EXPECT_EQ(ResolvePeriod(Rational(), Rational(-1, 50)), DefaultStepSize());
}

SystemModel Stored() {
    SystemModel system;
    system.start_time = Rational(1);
    system.stop_time = Rational(10);
    system.end_type = EndType::kEndTime;
    system.pacing = PacingMode::kRealTimeLimited;
    return system;
}

// Command line > system > default.
TEST(SystemModelTest, TakesTheSystemsSettingsWithoutOverrides) {
    const RunSettings settings = ResolveRunSettings(Stored(), RunOverrides {}, false);

    EXPECT_EQ(settings.start_time, Rational(1));
    EXPECT_EQ(settings.stop_time, Rational(10));
    EXPECT_EQ(settings.end_type, EndType::kEndTime);
    EXPECT_EQ(settings.pacing, PacingMode::kRealTimeLimited);
}

TEST(SystemModelTest, CommandLineOverridesTheSystem) {
    const RunSettings settings = ResolveRunSettings(Stored(), RunOverrides {Rational(2), EndType::kFirstComponent, PacingMode::kUnlimited}, false);

    EXPECT_EQ(settings.stop_time, Rational(2));
    EXPECT_EQ(settings.end_type, EndType::kFirstComponent);
    EXPECT_EQ(settings.pacing, PacingMode::kUnlimited);
}

TEST(SystemModelTest, DefaultsToFirstComponentRealTimeAndNoEndTime) {
    const RunSettings settings = ResolveRunSettings(SystemModel {}, RunOverrides {}, false);

    EXPECT_FALSE(settings.stop_time);
    EXPECT_EQ(settings.end_type, EndType::kFirstComponent);
    EXPECT_EQ(settings.pacing, PacingMode::kRealTimeLimited);
    EXPECT_EQ(settings.execution, ExecutionMode::kSequential);
}

// The execution mode: command line > system > sequential, headless or not.
TEST(SystemModelTest, TheCommandLineOverridesTheExecutionModeOfTheSystem) {
    SystemModel system = Stored();
    system.execution = ExecutionMode::kParallel;
    for (const bool headless : {false, true}) {
        EXPECT_EQ(ResolveRunSettings(system, RunOverrides {}, headless).execution, ExecutionMode::kParallel);
        RunOverrides overrides;
        overrides.execution = ExecutionMode::kSequential;
        EXPECT_EQ(ResolveRunSettings(system, overrides, headless).execution, ExecutionMode::kSequential);
        overrides.execution = ExecutionMode::kParallel;
        EXPECT_EQ(ResolveRunSettings(Stored(), overrides, headless).execution, ExecutionMode::kParallel);
    }
}

// Headless runs ignore the stored pacing mode unless the command line sets one.
TEST(SystemModelTest, HeadlessRunsAreUnlimitedUnlessTheCommandLineSaysOtherwise) {
    EXPECT_EQ(ResolveRunSettings(Stored(), RunOverrides {}, true).pacing, PacingMode::kUnlimited);
    RunOverrides overrides;
    overrides.pacing = PacingMode::kRealTimeLimited;
    EXPECT_EQ(ResolveRunSettings(Stored(), overrides, true).pacing, PacingMode::kRealTimeLimited);
}

}  // namespace
}  // namespace vecosim::cosim
