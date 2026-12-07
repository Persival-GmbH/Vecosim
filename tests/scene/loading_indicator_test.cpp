// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/loading_indicator.h"

#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

using std::chrono::milliseconds;

const std::chrono::steady_clock::time_point kStart {};

TEST(LoadingIndicatorTest, IsHiddenWithoutLoading) {
    LoadingIndicator indicator;

    EXPECT_FALSE(indicator.IsVisible());
    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(1000)));
    EXPECT_FALSE(indicator.LoadingSince());
}

TEST(LoadingIndicatorTest, AppearsOnlyAfterTheDelay) {
    LoadingIndicator indicator(milliseconds(250));

    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart));
    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(249)));
    EXPECT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(250)));
    EXPECT_EQ(indicator.LoadingSince(), kStart);
}

TEST(LoadingIndicatorTest, QuickLoadsDoNotShowIt) {
    LoadingIndicator indicator(milliseconds(250));

    indicator.Update(LoadPhase::kScene, kStart);
    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(100)));
    // A new load phase starts its own delay.
    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(300)));
    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(500)));
    EXPECT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(550)));
}

TEST(LoadingIndicatorTest, StaysVisibleUntilAFrameIsComplete) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(0));
    indicator.Update(LoadPhase::kScene, kStart);

    for (int frame = 1; frame <= 20; ++frame) {
        EXPECT_EQ(indicator.Update(LoadPhase::kScene, kStart + milliseconds(250 * frame)), true) << frame;
    }
    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(6000)));
    EXPECT_FALSE(indicator.IsVisible());
}

TEST(LoadingIndicatorTest, CanAppearAgainForANewLoadPhase) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(0));
    indicator.Update(LoadPhase::kScene, kStart);
    ASSERT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(300)));
    indicator.Update(LoadPhase::kNone, kStart + milliseconds(400));

    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(1000)));
    EXPECT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(1300)));
}

TEST(LoadingIndicatorTest, ReadingTheTraceFileComesFirst) {
    EXPECT_EQ(LoadPhaseOf(false, false), LoadPhase::kNone);
    EXPECT_EQ(LoadPhaseOf(false, true), LoadPhase::kScene);
    EXPECT_EQ(LoadPhaseOf(true, false), LoadPhase::kTraceFile);
    EXPECT_EQ(LoadPhaseOf(true, true), LoadPhase::kTraceFile);
}

TEST(LoadingIndicatorTest, SwitchingFromTheTraceFileToTheSceneKeepsItVisible) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(0));
    indicator.Update(LoadPhase::kTraceFile, kStart);
    ASSERT_TRUE(indicator.Update(LoadPhase::kTraceFile, kStart + milliseconds(300)));
    EXPECT_EQ(indicator.Phase(), LoadPhase::kTraceFile);

    EXPECT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(350)));
    EXPECT_EQ(indicator.Phase(), LoadPhase::kScene);
    EXPECT_EQ(indicator.LoadingSince(), kStart);

    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(400)));
    EXPECT_EQ(indicator.Phase(), LoadPhase::kNone);
}

TEST(LoadingIndicatorTest, ChangingPhasesWithinTheDelayDoesNotRestartIt) {
    LoadingIndicator indicator(milliseconds(250));

    EXPECT_FALSE(indicator.Update(LoadPhase::kTraceFile, kStart));
    EXPECT_FALSE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(200)));
    EXPECT_TRUE(indicator.Update(LoadPhase::kScene, kStart + milliseconds(250)));
}

TEST(LoadingIndicatorTest, LingersBrieflyAfterLoadingHasEnded) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(150));
    indicator.Update(LoadPhase::kTraceFile, kStart);
    ASSERT_TRUE(indicator.Update(LoadPhase::kTraceFile, kStart + milliseconds(300)));

    EXPECT_TRUE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(320)));
    EXPECT_TRUE(indicator.IsLingering());
    EXPECT_EQ(indicator.Phase(), LoadPhase::kTraceFile);
    EXPECT_TRUE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(469)));

    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(470)));
    EXPECT_FALSE(indicator.IsLingering());
    EXPECT_EQ(indicator.Phase(), LoadPhase::kNone);
    EXPECT_FALSE(indicator.LoadingSince());
}

TEST(LoadingIndicatorTest, ShortPausesBetweenLoadsDoNotHideIt) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(150));
    indicator.Update(LoadPhase::kTraceFile, kStart);
    ASSERT_TRUE(indicator.Update(LoadPhase::kTraceFile, kStart + milliseconds(300)));

    // E.g. playback: a slowly read frame arrives and the next one is requested shortly after.
    for (int frame = 1; frame <= 5; ++frame) {
        const auto frame_start = kStart + milliseconds(300 * frame);
        EXPECT_TRUE(indicator.Update(LoadPhase::kNone, frame_start + milliseconds(10))) << frame;
        EXPECT_TRUE(indicator.Update(LoadPhase::kTraceFile, frame_start + milliseconds(20))) << frame;
        EXPECT_FALSE(indicator.IsLingering()) << frame;
    }
    EXPECT_EQ(indicator.LoadingSince(), kStart);
}

TEST(LoadingIndicatorTest, DoesNotLingerIfItWasNotShown) {
    LoadingIndicator indicator(milliseconds(250), milliseconds(150));
    indicator.Update(LoadPhase::kScene, kStart);

    EXPECT_FALSE(indicator.Update(LoadPhase::kNone, kStart + milliseconds(100)));
    EXPECT_FALSE(indicator.IsLingering());
    EXPECT_FALSE(indicator.LoadingSince());
}

}  // namespace
}  // namespace vecosim::scene
