// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/pacer.h"

#include <atomic>
#include <chrono>

#include <gtest/gtest.h>

#include "cosim_test_support.h"

namespace vecosim::cosim {
namespace {

using std::chrono::milliseconds;
using test::FakeClock;

TEST(PacerTest, TheFirstCallSetsTheReferenceWithoutWaiting) {
    FakeClock clock;
    clock.Advance(milliseconds(1000));
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    const std::atomic<bool> stop {false};

    EXPECT_TRUE(pacer.WaitUntil(Rational(5), stop));

    EXPECT_TRUE(clock.Sleeps().empty());
}

// Never faster than real time.
TEST(PacerTest, RealTimeLimitedWaitsUntilTheWallClockReachesTheSimulationTime) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    const std::atomic<bool> stop {false};
    pacer.WaitUntil(Rational(1), stop);

    EXPECT_TRUE(pacer.WaitUntil(Rational(13, 10), stop));

    EXPECT_EQ(clock.Elapsed(), milliseconds(300));
    // Slices of at most 50 ms, so a stop request is noticed quickly.
    EXPECT_EQ(clock.Sleeps().size(), 6U);
}

TEST(PacerTest, DoesNotWaitWhenTheTimeHasAlreadyPassed) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    const std::atomic<bool> stop {false};
    pacer.WaitUntil(Rational(), stop);
    clock.Advance(milliseconds(100));

    EXPECT_TRUE(pacer.WaitUntil(Rational(1, 10), stop));

    EXPECT_TRUE(clock.Sleeps().empty());
}

// After a slow phase the reference is reset; the simulation does not catch up.
TEST(PacerTest, ResetsTheReferenceWhenLate) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    const std::atomic<bool> stop {false};
    pacer.WaitUntil(Rational(), stop);
    clock.Advance(milliseconds(500));  // a slow step

    pacer.WaitUntil(Rational(1, 10), stop);  // late by 400 ms: no wait, new reference
    pacer.WaitUntil(Rational(2, 10), stop);

    EXPECT_EQ(clock.Elapsed(), milliseconds(600));
}

TEST(PacerTest, ResetStartsANewReference) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    const std::atomic<bool> stop {false};
    pacer.WaitUntil(Rational(), stop);
    pacer.Reset();

    EXPECT_TRUE(pacer.WaitUntil(Rational(10), stop));

    EXPECT_TRUE(clock.Sleeps().empty());
}

TEST(PacerTest, UnlimitedNeverWaits) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kUnlimited);
    const std::atomic<bool> stop {false};

    EXPECT_TRUE(pacer.WaitUntil(Rational(), stop));
    EXPECT_TRUE(pacer.WaitUntil(Rational(100), stop));

    EXPECT_TRUE(clock.Sleeps().empty());
}

TEST(PacerTest, AStopRequestEndsTheWait) {
    FakeClock clock;
    Pacer pacer(clock, PacingMode::kRealTimeLimited);
    std::atomic<bool> stop {false};
    pacer.WaitUntil(Rational(), stop);
    clock.on_sleep = [&stop] { stop = true; };

    EXPECT_FALSE(pacer.WaitUntil(Rational(10), stop));

    EXPECT_EQ(clock.Sleeps().size(), 1U);
    EXPECT_FALSE(Pacer(clock, PacingMode::kUnlimited).WaitUntil(Rational(), stop));
}

TEST(SteadyClockTest, SleepsUntilTheGivenTime) {
    SteadyClock clock;
    const Clock::TimePoint start = clock.Now();

    clock.SleepUntil(start + milliseconds(1));

    EXPECT_GE(clock.Now(), start + milliseconds(1));
}

}  // namespace
}  // namespace vecosim::cosim
