// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_image_reader.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

#include <gtest/gtest.h>

#include "render/environment_map/sky_paths.h"
#include "support/temp_directory.h"

namespace vecosim::render {
namespace {

/// Git LFS pointer files are a few hundred bytes; the real cube maps are several kilobytes.
constexpr std::uintmax_t kLfsPointerMaxSize = 1024;

/// Generous upper bound for one background read, so that a hanging read fails the test instead of blocking it.
constexpr std::chrono::milliseconds kReadTimeout {60000};

std::filesystem::path SkyRoot() { return {VECOSIM_SKY_ASSETS_DIR}; }

bool SkyAssetsAvailable() {
    std::error_code error;
    const auto size = std::filesystem::file_size(SpecularKtxPath(SkyDirectory(SkyRoot(), SkyType::kClear)), error);
    return !error && size > kLfsPointerMaxSize;
}

TEST(ReadSkyImagesTest, ReportsAMissingSkyDirectory) {
    const test::TempDirectory directory;
    std::string error;

    EXPECT_FALSE(ReadSkyImages(directory.Path() / "clear", &error).has_value());
    EXPECT_NE(error.find("irradiance.ktx2"), std::string::npos) << error;
}

TEST(ReadSkyImagesTest, ReadsNothingWhenCanceledBeforehand) {
    const test::TempDirectory directory;
    const std::atomic<bool> cancel {true};
    std::string error;

    EXPECT_FALSE(ReadSkyImages(directory.Path() / "clear", &error, &cancel).has_value());
    EXPECT_TRUE(error.empty()) << "a cancellation is no failure: " << error;
}

TEST(ReadSkyImagesTest, ReadsBothCubeMapsOfASky) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    std::string error;
    const auto images = ReadSkyImages(SkyDirectory(SkyRoot(), SkyType::kFullyClouded), &error);

    ASSERT_TRUE(images.has_value()) << error;
    EXPECT_EQ(images->irradiance.Size(), 32);
    EXPECT_EQ(images->specular.Levels(), kPrefilterMipLevels);
}

TEST(SkyImageReaderTest, IsIdleInitially) {
    SkyImageReader reader;

    EXPECT_FALSE(reader.Busy());
    EXPECT_FALSE(reader.TakeResult().has_value());
    reader.Cancel();  // nothing to cancel
    EXPECT_FALSE(reader.Busy());
}

TEST(SkyImageReaderTest, ReportsAFailedReadWithItsSky) {
    const test::TempDirectory directory;
    SkyImageReader reader;

    ASSERT_TRUE(reader.Start(SkyType::kPartiallyCloudy, directory.Path() / "partially_cloudy", nullptr));
    EXPECT_TRUE(reader.Busy());
    const auto result = reader.TakeResult(kReadTimeout);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->sky, SkyType::kPartiallyCloudy);
    EXPECT_FALSE(result->images.has_value());
    EXPECT_FALSE(result->canceled);
    EXPECT_NE(result->error.find("does not exist"), std::string::npos) << result->error;
    EXPECT_FALSE(reader.Busy()) << "taking the result ends the read";
}

TEST(SkyImageReaderTest, StartsOnlyOneReadAtATime) {
    const test::TempDirectory directory;
    SkyImageReader reader;
    ASSERT_TRUE(reader.Start(SkyType::kClear, directory.Path() / "clear", nullptr));
    std::string error;

    EXPECT_FALSE(reader.Start(SkyType::kFullyClouded, directory.Path() / "fully_clouded", &error));
    EXPECT_FALSE(error.empty());

    ASSERT_TRUE(reader.TakeResult(kReadTimeout).has_value());
    EXPECT_TRUE(reader.Start(SkyType::kFullyClouded, directory.Path() / "fully_clouded", nullptr)) << "a new read starts once the result is taken";
}

TEST(SkyImageReaderTest, CancelingWaitsForTheReadAndDropsItsResult) {
    const test::TempDirectory directory;
    SkyImageReader reader;
    ASSERT_TRUE(reader.Start(SkyType::kClear, directory.Path() / "clear", nullptr));

    reader.Cancel();

    EXPECT_FALSE(reader.Busy());
    EXPECT_FALSE(reader.TakeResult().has_value());
}

TEST(SkyImageReaderTest, CancelingARealReadDropsItAndAllowsTheNextOne) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    SkyImageReader reader;
    ASSERT_TRUE(reader.Start(SkyType::kClear, SkyDirectory(SkyRoot(), SkyType::kClear), nullptr));

    reader.Cancel();

    EXPECT_FALSE(reader.Busy());
    EXPECT_FALSE(reader.TakeResult().has_value());
    ASSERT_TRUE(reader.Start(SkyType::kFullyClouded, SkyDirectory(SkyRoot(), SkyType::kFullyClouded), nullptr));
    const auto result = reader.TakeResult(kReadTimeout);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->sky, SkyType::kFullyClouded);
    EXPECT_TRUE(result->images.has_value()) << result->error;
}

TEST(SkyImageReaderTest, DestroyingABusyReaderJoinsItsThread) {
    const test::TempDirectory directory;
    {
        SkyImageReader reader;
        ASSERT_TRUE(reader.Start(SkyType::kClear, directory.Path() / "clear", nullptr));
    }  // must neither crash nor leave a thread behind (checked by the sanitizer build)
    SUCCEED();
}

TEST(SkyImageReaderTest, ReadsASkyInTheBackground) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    SkyImageReader reader;
    ASSERT_TRUE(reader.Start(SkyType::kClear, SkyDirectory(SkyRoot(), SkyType::kClear), nullptr));

    const auto result = reader.TakeResult(kReadTimeout);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->sky, SkyType::kClear);
    ASSERT_TRUE(result->images.has_value()) << result->error;
    EXPECT_EQ(result->images->specular.Size(), 1024);
}

}  // namespace
}  // namespace vecosim::render
