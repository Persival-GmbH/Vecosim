// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "playback/timeline.h"

#include <limits>

#include <gtest/gtest.h>

namespace vecosim::playback {
namespace {

constexpr std::int64_t kStart = 5'000'000'000;
constexpr std::int64_t kStep = 50'000'000;

Timeline RegularTimeline() { return Timeline::FromTimestamps({kStart, kStart + kStep, kStart + 2 * kStep}); }

TEST(TimelineTest, UsesTimesRelativeToFirstFrame) {
    const Timeline timeline = RegularTimeline();

    EXPECT_EQ(timeline.FrameCount(), 3U);
    EXPECT_EQ(timeline.TimeOf(0), 0);
    EXPECT_EQ(timeline.TimeOf(2), 2 * kStep);
    EXPECT_EQ(timeline.Duration(), 2 * kStep);
    EXPECT_FALSE(timeline.UsesFallbackInterval());
}

TEST(TimelineTest, FindsFrameAtOrBeforeTime) {
    const Timeline timeline = RegularTimeline();

    EXPECT_EQ(timeline.FrameAtOrBefore(-1), 0U);
    EXPECT_EQ(timeline.FrameAtOrBefore(0), 0U);
    EXPECT_EQ(timeline.FrameAtOrBefore(kStep - 1), 0U);
    EXPECT_EQ(timeline.FrameAtOrBefore(kStep), 1U);
    EXPECT_EQ(timeline.FrameAtOrBefore(10 * kStep), 2U);
}

TEST(TimelineTest, FallsBackToFixedIntervalForMissingTimestamps) {
    const Timeline timeline = Timeline::FromTimestamps({kStart, std::nullopt, kStart + 2 * kStep});

    EXPECT_TRUE(timeline.UsesFallbackInterval());
    EXPECT_EQ(timeline.TimeOf(2), 2 * kFallbackFrameInterval);
}

TEST(TimelineTest, FallsBackToFixedIntervalForNonIncreasingTimestamps) {
    const Timeline timeline = Timeline::FromTimestamps({0, 0, 0});

    EXPECT_TRUE(timeline.UsesFallbackInterval());
    EXPECT_EQ(timeline.Duration(), 2 * kFallbackFrameInterval);
}

TEST(TimelineTest, FallsBackToFixedIntervalIfOffsetsOverflow) {
    const Timeline timeline = Timeline::FromTimestamps({std::numeric_limits<std::int64_t>::min() + 1, std::numeric_limits<std::int64_t>::max()});

    EXPECT_TRUE(timeline.UsesFallbackInterval());
}

TEST(TimelineTest, HandlesSingleFrameWithoutTimestamp) {
    const Timeline timeline = Timeline::FromTimestamps({std::nullopt});

    EXPECT_EQ(timeline.FrameCount(), 1U);
    EXPECT_EQ(timeline.Duration(), 0);
    EXPECT_FALSE(timeline.UsesFallbackInterval());
}

TEST(TimelineTest, HandlesEmptyTrace) {
    const Timeline timeline = Timeline::FromTimestamps({});

    EXPECT_EQ(timeline.FrameCount(), 0U);
    EXPECT_EQ(timeline.Duration(), 0);
    EXPECT_EQ(timeline.FrameAtOrBefore(0), 0U);
}

}  // namespace
}  // namespace vecosim::playback
