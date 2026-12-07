// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/sky_selection.h"

#include <array>

#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

using render::SkyType;
using weather::CloudCover;

/// Every sky the user can pick in the settings.
constexpr std::array<SkyType, 3> kSelectableSkies {SkyType::kClear, SkyType::kPartiallyCloudy, SkyType::kFullyClouded};

// ---------------------------------------------------------------------------
// DeriveEffectiveSkyTypeTest
// Pure mapping from the ground truth cloud cover to the rendered sky.
// ---------------------------------------------------------------------------

TEST(DeriveEffectiveSkyTypeTest, MapsEachCloudCoverToItsSky) {
    EXPECT_EQ(DeriveEffectiveSkyType(SkyType::kFullyClouded, CloudCover::kClear, true), SkyType::kClear);
    EXPECT_EQ(DeriveEffectiveSkyType(SkyType::kClear, CloudCover::kPartlyCloudy, true), SkyType::kPartiallyCloudy);
    EXPECT_EQ(DeriveEffectiveSkyType(SkyType::kClear, CloudCover::kOvercast, true), SkyType::kFullyClouded);
}

TEST(DeriveEffectiveSkyTypeTest, KeepsTheSelectedSkyWhenTheTraceDoesNotDescribeTheCover) {
    for (const auto selected : kSelectableSkies) {
        EXPECT_EQ(DeriveEffectiveSkyType(selected, std::nullopt, true), selected) << "selected " << static_cast<int>(selected);
    }
}

TEST(DeriveEffectiveSkyTypeTest, KeepsTheSelectedSkyWhileTheEffectsAreDisabled) {
    for (const auto selected : kSelectableSkies) {
        for (const auto cover : {CloudCover::kClear, CloudCover::kPartlyCloudy, CloudCover::kOvercast}) {
            EXPECT_EQ(DeriveEffectiveSkyType(selected, cover, false), selected) << "selected " << static_cast<int>(selected) << ", cover " << static_cast<int>(cover);
        }
    }
}

// The user's choice is never overwritten, so switching the effects off has to bring it straight back rather than leave
// the scene under the sky the last trace happened to describe.
TEST(DeriveEffectiveSkyTypeTest, TheUsersChoiceReappearsAsSoonAsTheOverrideStops) {
    const SkyType selected = SkyType::kClear;

    EXPECT_EQ(DeriveEffectiveSkyType(selected, CloudCover::kOvercast, true), SkyType::kFullyClouded);
    EXPECT_EQ(DeriveEffectiveSkyType(selected, CloudCover::kOvercast, false), selected);
    EXPECT_EQ(DeriveEffectiveSkyType(selected, std::nullopt, true), selected);
}

}  // namespace
}  // namespace vecosim::visualization
