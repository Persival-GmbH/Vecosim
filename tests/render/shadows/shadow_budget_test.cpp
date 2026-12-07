// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shadows/shadow_budget.h"

#include <cstdint>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr std::int64_t kMebibyte = 1024LL * 1024;
constexpr std::int64_t kGibibyte = 1024 * kMebibyte;

TEST(ShadowBudgetTest, ShadowMapBytesFollowTheCascadeLayout) {
    EXPECT_EQ(ShadowMapBytes(ShadowQuality::kOff), 0);
    EXPECT_EQ(ShadowMapBytes(ShadowQuality::kLow), 2048LL * 2048 * 4 * 3);
    EXPECT_EQ(ShadowMapBytes(ShadowQuality::kMedium), 4096LL * 4096 * 4 * 4);
    EXPECT_EQ(ShadowMapBytes(ShadowQuality::kHigh), 8192LL * 8192 * 4 * 5);
    EXPECT_EQ(ShadowMapBytes(ShadowQuality::kUltra), 12288LL * 12288 * 4 * 5);
}

TEST(ShadowBudgetTest, UnknownMemoryKeepsTheRequestedQuality) {
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kUltra, std::nullopt), ShadowQuality::kUltra);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kHigh, std::nullopt), ShadowQuality::kHigh);
}

TEST(ShadowBudgetTest, AQualityThatFitsIntoHalfTheAvailableMemoryIsKept) {
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kUltra, 8 * kGibibyte), ShadowQuality::kUltra);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kHigh, 3 * kGibibyte), ShadowQuality::kHigh);
}

TEST(ShadowBudgetTest, UltraFallsBackToTheHighestQualityThatFits) {
    // Ultra needs about 2.8 GiB and High 1.25 GiB: with 4 GiB available, half of it only fits High.
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kUltra, 4 * kGibibyte), ShadowQuality::kHigh);
    // With 1 GiB, only Medium (256 MiB) fits into 512 MiB.
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kUltra, kGibibyte), ShadowQuality::kMedium);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kHigh, kGibibyte), ShadowQuality::kMedium);
}

TEST(ShadowBudgetTest, TheBudgetIsHalfTheAvailableMemory) {
    const std::int64_t high = ShadowMapBytes(ShadowQuality::kHigh);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kHigh, 2 * high), ShadowQuality::kHigh);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kHigh, (2 * high) - 2), ShadowQuality::kMedium);
}

TEST(ShadowBudgetTest, NeverFallsBelowLow) { EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kUltra, 16 * kMebibyte), ShadowQuality::kLow); }

TEST(ShadowBudgetTest, SmallQualitiesAreNotChecked) {
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kMedium, 16 * kMebibyte), ShadowQuality::kMedium);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kLow, 16 * kMebibyte), ShadowQuality::kLow);
    EXPECT_EQ(ShadowQualityWithinBudget(ShadowQuality::kOff, 0), ShadowQuality::kOff);
}

TEST(ShadowBudgetTest, QualitiesHaveTheirUserVisibleNames) {
    EXPECT_EQ(ShadowQualityName(ShadowQuality::kOff), "Off");
    EXPECT_EQ(ShadowQualityName(ShadowQuality::kLow), "Low");
    EXPECT_EQ(ShadowQualityName(ShadowQuality::kMedium), "Medium");
    EXPECT_EQ(ShadowQualityName(ShadowQuality::kHigh), "High");
    EXPECT_EQ(ShadowQualityName(ShadowQuality::kUltra), "Ultra");
}

}  // namespace
}  // namespace vecosim::render
