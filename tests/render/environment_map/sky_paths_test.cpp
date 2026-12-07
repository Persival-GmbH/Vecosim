// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_paths.h"

#include <cstring>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

TEST(SkyPathsTest, EverySkyHasItsOwnDirectory) {
    EXPECT_EQ(SkyDirectoryName(SkyType::kClear), "clear");
    EXPECT_EQ(SkyDirectoryName(SkyType::kPartiallyCloudy), "partially_cloudy");
    EXPECT_EQ(SkyDirectoryName(SkyType::kFullyClouded), "fully_clouded");
}

TEST(SkyPathsTest, SkyDirectoryIsBelowTheSkyRoot) {
    EXPECT_EQ(SkyDirectory("/assets/sky", SkyType::kClear), std::filesystem::path("/assets/sky/clear"));
    EXPECT_EQ(SkyDirectory("/assets/sky", SkyType::kFullyClouded), std::filesystem::path("/assets/sky/fully_clouded"));
}

TEST(SkyPathsTest, IrradianceKtxPathBuildsCorrectPath) {
    EXPECT_EQ(IrradianceKtxPath("/assets/sky/clear"), std::filesystem::path("/assets/sky/clear/irradiance.ktx2"));
    EXPECT_EQ(IrradianceKtxPath("/assets/sky/fully_clouded"), std::filesystem::path("/assets/sky/fully_clouded/irradiance.ktx2"));
}

TEST(SkyPathsTest, SpecularKtxPathBuildsCorrectPath) {
    EXPECT_EQ(SpecularKtxPath("/assets/sky/clear"), std::filesystem::path("/assets/sky/clear/specular.ktx2"));
    EXPECT_EQ(SpecularKtxPath("/assets/sky/partially_cloudy"), std::filesystem::path("/assets/sky/partially_cloudy/specular.ktx2"));
}

TEST(SkyPathsTest, ConstantsHaveExpectedValues) {
    EXPECT_EQ(kCubeMapFaces, 6);
    EXPECT_EQ(kPrefilterMipLevels, 5);
    EXPECT_STREQ(kIrradianceKtxFileName, "irradiance.ktx2");
    EXPECT_STREQ(kSpecularKtxFileName, "specular.ktx2");
}

}  // namespace
}  // namespace vecosim::render
