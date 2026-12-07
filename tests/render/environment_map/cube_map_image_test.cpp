// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/cube_map_image.h"

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "render/environment_map/sky_paths.h"
#include "support/temp_directory.h"

namespace vecosim::render {
namespace {

/// Git LFS pointer files are a few hundred bytes; the real cube maps are several kilobytes.
constexpr std::uintmax_t kLfsPointerMaxSize = 1024;

std::filesystem::path SkyRoot() { return {VECOSIM_SKY_ASSETS_DIR}; }

/// True if the sky assets were fetched from Git LFS (and are not just pointer files).
bool SkyAssetsAvailable() {
    std::error_code error;
    const auto size = std::filesystem::file_size(IrradianceKtxPath(SkyDirectory(SkyRoot(), SkyType::kClear)), error);
    return !error && size > kLfsPointerMaxSize;
}

void WriteFile(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
}

TEST(CubeMapImageTest, ReportsAMissingFile) {
    const test::TempDirectory directory;
    std::string error;

    EXPECT_FALSE(CubeMapImage::LoadKtx2(directory.Path() / "missing.ktx2", &error).has_value());
    EXPECT_NE(error.find("missing.ktx2"), std::string::npos) << error;
    EXPECT_NE(error.find("does not exist"), std::string::npos) << error;
}

TEST(CubeMapImageTest, ReportsAFileThatIsNoKtx2File) {
    const test::TempDirectory directory;
    const auto path = directory.Path() / "broken.ktx2";
    WriteFile(path, "this is not a KTX2 file");
    std::string error;

    EXPECT_FALSE(CubeMapImage::LoadKtx2(path, &error).has_value());
    EXPECT_NE(error.find("not a valid KTX2 file"), std::string::npos) << error;
}

TEST(CubeMapImageTest, ReportsADirectoryInsteadOfAFile) {
    const test::TempDirectory directory;
    std::string error;

    EXPECT_FALSE(CubeMapImage::LoadKtx2(directory.Path(), &error).has_value());
    EXPECT_FALSE(error.empty());
}

TEST(CubeMapImageTest, AcceptsANullErrorPointer) {
    const test::TempDirectory directory;
    EXPECT_FALSE(CubeMapImage::LoadKtx2(directory.Path() / "missing.ktx2", nullptr).has_value());
}

TEST(CubeMapImageTest, ReadsEveryIrradianceMap) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    for (const SkyType sky : {SkyType::kClear, SkyType::kPartiallyCloudy, SkyType::kFullyClouded}) {
        std::string error;
        const auto image = CubeMapImage::LoadKtx2(IrradianceKtxPath(SkyDirectory(SkyRoot(), sky)), &error);
        ASSERT_TRUE(image.has_value()) << error;
        EXPECT_EQ(image->Size(), 32);
        EXPECT_EQ(image->Levels(), 1);
        EXPECT_EQ(image->FaceBytes(0), std::size_t {32} * 32 * CubeMapImage::kBytesPerTexel);
    }
}

TEST(CubeMapImageTest, ReadsTheSpecularMapWithAllMipLevels) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    std::string error;
    const auto image = CubeMapImage::LoadKtx2(SpecularKtxPath(SkyDirectory(SkyRoot(), SkyType::kClear)), &error);

    ASSERT_TRUE(image.has_value()) << error;
    EXPECT_EQ(image->Size(), 1024);
    ASSERT_EQ(image->Levels(), kPrefilterMipLevels);
    for (int level = 0; level < image->Levels(); ++level) {
        EXPECT_EQ(image->LevelSize(level), 1024 >> level);
        for (int face = 0; face < kCubeMapFaces; ++face) {
            EXPECT_NE(image->FaceData(level, face), nullptr);
        }
    }
    // The faces are distinct images, not one face repeated.
    EXPECT_NE(image->FaceData(0, 0), image->FaceData(0, 1));
}

TEST(CubeMapImageTest, ReportsATruncatedFile) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    constexpr std::size_t kKeptBytes = 4096;
    std::ifstream source(SpecularKtxPath(SkyDirectory(SkyRoot(), SkyType::kClear)), std::ios::binary);
    std::string head(kKeptBytes, '\0');
    source.read(head.data(), static_cast<std::streamsize>(head.size()));
    const test::TempDirectory directory;
    const auto path = directory.Path() / "truncated.ktx2";
    WriteFile(path, head);
    std::string error;

    EXPECT_FALSE(CubeMapImage::LoadKtx2(path, &error).has_value());
    EXPECT_NE(error.find("truncated.ktx2"), std::string::npos) << error;
}

TEST(CubeMapImageTest, RejectsLevelsAndFacesOutOfRange) {
    if (!SkyAssetsAvailable()) {
        GTEST_SKIP() << "sky assets not fetched from Git LFS";
    }
    const auto image = CubeMapImage::LoadKtx2(IrradianceKtxPath(SkyDirectory(SkyRoot(), SkyType::kClear)), nullptr);
    ASSERT_TRUE(image.has_value());

    EXPECT_THROW(static_cast<void>(image->FaceData(1, 0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(image->FaceData(0, 6)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(image->FaceData(-1, 0)), std::out_of_range);
    EXPECT_EQ(image->LevelSize(5), 0);
    EXPECT_EQ(image->FaceBytes(-1), 0U);
}

}  // namespace
}  // namespace vecosim::render
