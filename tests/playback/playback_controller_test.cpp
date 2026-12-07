// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "playback/playback_controller.h"

#include <gtest/gtest.h>

namespace vecosim::playback {
namespace {

using std::chrono::milliseconds;

// Four frames, 100 ms apart.
PlaybackController MakeController() { return PlaybackController(Timeline::FromTimestamps({0, 100'000'000, 200'000'000, 300'000'000})); }

TEST(PlaybackControllerTest, StartsPausedAtFirstFrame) {
    const PlaybackController controller = MakeController();

    EXPECT_EQ(controller.CurrentFrame(), 0U);
    EXPECT_FALSE(controller.IsPlaying());
}

TEST(PlaybackControllerTest, StepsForwardAndBackwardWithinBounds) {
    PlaybackController controller = MakeController();

    EXPECT_FALSE(controller.Previous());
    EXPECT_TRUE(controller.Next());
    EXPECT_EQ(controller.CurrentFrame(), 1U);
    EXPECT_TRUE(controller.Previous());
    EXPECT_EQ(controller.CurrentFrame(), 0U);
    controller.Seek(3);
    EXPECT_FALSE(controller.Next());
}

TEST(PlaybackControllerTest, SteppingPausesPlayback) {
    PlaybackController controller = MakeController();
    controller.Play();

    controller.Next();

    EXPECT_FALSE(controller.IsPlaying());
}

TEST(PlaybackControllerTest, AdvancesAlongTimestampsInRealTime) {
    PlaybackController controller = MakeController();
    controller.Play();

    EXPECT_FALSE(controller.Advance(milliseconds(50)));
    EXPECT_TRUE(controller.Advance(milliseconds(60)));
    EXPECT_EQ(controller.CurrentFrame(), 1U);
    EXPECT_TRUE(controller.Advance(milliseconds(150)));
    EXPECT_EQ(controller.CurrentFrame(), 2U);
}

TEST(PlaybackControllerTest, StopsAtLastFrame) {
    PlaybackController controller = MakeController();
    controller.Play();

    EXPECT_TRUE(controller.Advance(milliseconds(10'000)));

    EXPECT_EQ(controller.CurrentFrame(), 3U);
    EXPECT_FALSE(controller.IsPlaying());
}

TEST(PlaybackControllerTest, PlayAtEndRestartsFromBeginning) {
    PlaybackController controller = MakeController();
    controller.Seek(3);

    controller.Play();

    EXPECT_EQ(controller.CurrentFrame(), 0U);
    EXPECT_TRUE(controller.IsPlaying());
}

TEST(PlaybackControllerTest, DoesNotAdvanceWhilePaused) {
    PlaybackController controller = MakeController();

    EXPECT_FALSE(controller.Advance(milliseconds(500)));
    EXPECT_EQ(controller.CurrentFrame(), 0U);
}

TEST(PlaybackControllerTest, SeekContinuesFromNewPosition) {
    PlaybackController controller = MakeController();
    controller.Play();

    EXPECT_TRUE(controller.Seek(2));
    EXPECT_TRUE(controller.IsPlaying());
    EXPECT_TRUE(controller.Advance(milliseconds(100)));
    EXPECT_EQ(controller.CurrentFrame(), 3U);
}

TEST(PlaybackControllerTest, ClampsSeekToLastFrame) {
    PlaybackController controller = MakeController();

    EXPECT_TRUE(controller.Seek(99));
    EXPECT_EQ(controller.CurrentFrame(), 3U);
}

TEST(PlaybackControllerTest, DoesNotPlaySingleFrame) {
    PlaybackController controller(Timeline::FromTimestamps({0}));

    controller.Play();

    EXPECT_FALSE(controller.IsPlaying());
}

}  // namespace
}  // namespace vecosim::playback
