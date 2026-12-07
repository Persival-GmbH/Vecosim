// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/asset_directory.h"

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::platform {
namespace {

TEST(AssetDirectoryTest, ListsInstalledLayoutsBeforeSourceTree) {
    const auto candidates = AssetDirectoryCandidates("/usr/bin", "/src/vecosim/assets");

    ASSERT_EQ(candidates.size(), 3U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/usr/share/vecosim/assets"));
    EXPECT_EQ(candidates[1], std::filesystem::path("/usr/bin/assets"));
    EXPECT_EQ(candidates[2], std::filesystem::path("/src/vecosim/assets"));
}

TEST(AssetDirectoryTest, OmitsUnknownSourceTree) { EXPECT_EQ(AssetDirectoryCandidates("/usr/bin", "").size(), 2U); }

TEST(AssetDirectoryTest, FindsInstalledLinuxLayout) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "bin");
    std::filesystem::create_directories(root.Path() / "share" / "vecosim" / "assets" / "sky");
    std::filesystem::create_directories(root.Path() / "source_assets" / "sky");

    EXPECT_EQ(FindAssetDirectory(root.Path() / "bin", root.Path() / "source_assets"), root.Path() / "share" / "vecosim" / "assets");
}

TEST(AssetDirectoryTest, FallsBackToSourceTree) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "build" / "src");
    std::filesystem::create_directories(root.Path() / "assets" / "sky");

    EXPECT_EQ(FindAssetDirectory(root.Path() / "build" / "src", root.Path() / "assets"), root.Path() / "assets");
}

TEST(AssetDirectoryTest, SkipsAssetsFolderWithoutSkyData) {
    // The build tree has a folder "assets" (a library's build folder) next to the executable.
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "build" / "src" / "assets");
    std::filesystem::create_directories(root.Path() / "assets" / "sky");

    EXPECT_EQ(FindAssetDirectory(root.Path() / "build" / "src", root.Path() / "assets"), root.Path() / "assets");
}

TEST(AssetDirectoryTest, ReturnsEmptyPathIfNothingExists) {
    const test::TempDirectory root;

    EXPECT_TRUE(FindAssetDirectory(root.Path() / "bin", root.Path() / "missing").empty());
}

}  // namespace
}  // namespace vecosim::platform
