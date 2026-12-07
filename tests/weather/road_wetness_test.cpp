// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/road_wetness.h"

#include <cmath>
#include <cstdint>
#include <limits>

#include <gtest/gtest.h>

namespace vecosim::weather {

namespace {

constexpr float kTolerance = 1e-5F;

/// Share of a sampled area whose puddle noise lies above the threshold of a puddle share.
double CoveredShare(const float puddle_share, const double origin_x, const double origin_y) {
    constexpr int kSamplesPerSide = 300;
    constexpr double kSpacingMeters = 0.37;  // not a multiple of the cells, so that the samples do not alias with them
    const float threshold = PuddleThreshold(puddle_share);
    int covered = 0;
    for (int i = 0; i < kSamplesPerSide; ++i) {
        for (int j = 0; j < kSamplesPerSide; ++j) {
            if (PuddleNoise(origin_x + i * kSpacingMeters, origin_y + j * kSpacingMeters) > threshold) {
                ++covered;
            }
        }
    }
    return static_cast<double>(covered) / (kSamplesPerSide * kSamplesPerSide);
}

}  // namespace

TEST(RoadWetnessTest, NoWaterFilmIsADryRoad) {
    for (const double water_film : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        const RoadWetness wetness = RoadWetnessFromWaterFilm(water_film);
        EXPECT_FALSE(wetness.IsWet()) << water_film;
    }
}

TEST(RoadWetnessTest, AMoistRoadIsFullyWetWithoutPuddles) {
    const RoadWetness wetness = RoadWetnessFromWaterFilm(0.1);
    EXPECT_NEAR(wetness.film, 1.0F, kTolerance);
    EXPECT_NEAR(wetness.puddle_share, 0.0F, kTolerance);
    EXPECT_NEAR(wetness.standing_water, 0.0F, kTolerance);
}

TEST(RoadWetnessTest, AThinnerFilmWetsTheRoadPartly) {
    const RoadWetness wetness = RoadWetnessFromWaterFilm(0.05);
    EXPECT_NEAR(wetness.film, 0.5F, kTolerance);
    EXPECT_NEAR(wetness.puddle_share, 0.0F, kTolerance);
}

TEST(RoadWetnessTest, AWetRoadHasPuddlesOnAShareOfItsSurface) {
    const RoadWetness wetness = RoadWetnessFromWaterFilm(1.0);
    EXPECT_NEAR(wetness.film, 1.0F, kTolerance);
    EXPECT_NEAR(wetness.puddle_share, 0.15F, kTolerance);
    EXPECT_NEAR(wetness.standing_water, 0.0F, kTolerance);
}

TEST(RoadWetnessTest, AFloodedRoadIsOneSurfaceOfWater) {
    for (const double water_film : {10.0, 50.0, 1000.0}) {
        const RoadWetness wetness = RoadWetnessFromWaterFilm(water_film);
        EXPECT_NEAR(wetness.puddle_share, 1.0F, kTolerance) << water_film;
        EXPECT_NEAR(wetness.standing_water, 1.0F, kTolerance) << water_film;
    }
}

TEST(RoadWetnessTest, MoreWaterNeverLooksDrier) {
    RoadWetness previous;
    for (int step = 0; step <= 2000; ++step) {
        const double water_film = step * 0.01;
        const RoadWetness wetness = RoadWetnessFromWaterFilm(water_film);
        EXPECT_GE(wetness.film, previous.film) << water_film;
        EXPECT_GE(wetness.puddle_share, previous.puddle_share) << water_film;
        EXPECT_GE(wetness.standing_water, previous.standing_water) << water_film;
        EXPECT_LE(wetness.film, 1.0F);
        EXPECT_LE(wetness.puddle_share, 1.0F);
        EXPECT_LE(wetness.standing_water, 1.0F);
        previous = wetness;
    }
}

TEST(RoadWetnessTest, TheCellHashIsDeterministicAndInTheUnitInterval) {
    EXPECT_EQ(PuddleCellHash(3, -7), PuddleCellHash(3, -7));
    EXPECT_NE(PuddleCellHash(3, -7), PuddleCellHash(-7, 3));
    for (std::int32_t x = -50; x < 50; ++x) {
        const float value = PuddleCellHash(x, (2 * x) + 1);
        EXPECT_GE(value, 0.0F);
        EXPECT_LT(value, 1.0F);
    }
}

TEST(RoadWetnessTest, ThePuddleNoiseIsSmoothAndInTheUnitInterval) {
    for (int step = 0; step < 300; ++step) {
        const double x = -20.0 + (step * 0.13);
        const float value = PuddleNoise(x, 3.0 * x);
        EXPECT_GE(value, 0.0F);
        EXPECT_LT(value, 1.0F);
        // continuous: a step of 1 cm changes it only a little, also far from the origin
        EXPECT_LT(std::abs(PuddleNoise(x + 0.01, 3.0 * x) - value), 0.05F) << x;
        EXPECT_LT(std::abs(PuddleNoise(x + 10000.01, 5000.0) - PuddleNoise(x + 10000.0, 5000.0)), 0.05F) << x;
    }
}

TEST(RoadWetnessTest, ThePuddleNoiseVariesOverTheGround) {
    float minimum = 1.0F;
    float maximum = 0.0F;
    for (int step = 0; step < 200; ++step) {
        const float value = PuddleNoise(step * 0.25, 7.0);
        minimum = std::fmin(minimum, value);
        maximum = std::fmax(maximum, value);
    }
    EXPECT_GT(maximum - minimum, 0.4F);
}

TEST(RoadWetnessTest, TheThresholdLeavesNoPuddlesWithoutShareAndCoversEverythingWithAFullShare) {
    EXPECT_GE(PuddleThreshold(0.0F), 1.0F);
    EXPECT_GE(PuddleThreshold(-0.5F), 1.0F);
    EXPECT_LE(PuddleThreshold(1.0F), 0.0F);
    EXPECT_LE(PuddleThreshold(2.0F), 0.0F);
}

TEST(RoadWetnessTest, TheThresholdFallsWithTheShare) {
    float previous = PuddleThreshold(0.0F);
    for (int step = 1; step <= 100; ++step) {
        const float share = static_cast<float>(step) * 0.01F;
        const float threshold = PuddleThreshold(share);
        EXPECT_LE(threshold, previous) << share;
        previous = threshold;
    }
}

TEST(RoadWetnessTest, PuddlesCoverTheirShareOfTheSurface) {
    // Sampled elsewhere than the table, so this checks the distribution, not the table against itself.
    for (const float share : {0.05F, 0.15F, 0.5F, 0.85F}) {
        EXPECT_NEAR(CoveredShare(share, 1234.5, -987.25), share, 0.03) << share;
    }
}

}  // namespace vecosim::weather
