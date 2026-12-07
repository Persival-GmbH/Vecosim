// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/bundled_fmus.h"

#include <fstream>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::platform {
namespace {

void CreateFile(const std::filesystem::path& file) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << "fmu";
}

TEST(BundledFmusTest, ListsInstalledLinuxLayoutBeforeWindowsLayout) {
    const auto candidates = BundledFmuDirectoryCandidates("/usr/bin", {});

    ASSERT_EQ(candidates.size(), 2U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/usr/share/vecosim/fmus"));
    EXPECT_EQ(candidates[1], std::filesystem::path("/usr/bin/fmus"));
}

TEST(BundledFmusTest, ListsTheBuildTreeFolderLast) {
    const auto candidates = BundledFmuDirectoryCandidates("/build/src", "/build/fmus");

    ASSERT_EQ(candidates.size(), 3U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/build/share/vecosim/fmus"));
    EXPECT_EQ(candidates[1], std::filesystem::path("/build/src/fmus"));
    EXPECT_EQ(candidates[2], std::filesystem::path("/build/fmus"));
}

TEST(BundledFmusTest, FindsNothingWithoutInstalledFmus) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "bin");

    EXPECT_TRUE(FindBundledFmus(root.Path() / "bin", root.Path() / "build" / "fmus").empty());
}

TEST(BundledFmusTest, FindsTheFmusOfTheFirstExistingFolderSorted) {
    const test::TempDirectory root;
    const auto installed = root.Path() / "share" / "vecosim" / "fmus";
    CreateFile(installed / "lidar.fmu");
    CreateFile(installed / "esmini.FMU");
    CreateFile(installed / "readme.txt");
    std::filesystem::create_directories(installed / "folder.fmu");
    CreateFile(root.Path() / "bin" / "fmus" / "other.fmu");

    CreateFile(root.Path() / "build" / "fmus" / "build.fmu");

    const auto fmus = FindBundledFmus(root.Path() / "bin", root.Path() / "build" / "fmus");

    ASSERT_EQ(fmus.size(), 2U);
    EXPECT_EQ(fmus[0], installed / "esmini.FMU");
    EXPECT_EQ(fmus[1], installed / "lidar.fmu");
}

TEST(BundledFmusTest, FindsTheWindowsLayout) {
    const test::TempDirectory root;
    CreateFile(root.Path() / "fmus" / "esmini.fmu");

    const auto fmus = FindBundledFmus(root.Path(), {});

    ASSERT_EQ(fmus.size(), 1U);
    EXPECT_EQ(fmus[0], root.Path() / "fmus" / "esmini.fmu");
}

TEST(BundledFmusTest, FindsTheFmusOfTheBuildTree) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "build" / "src");
    CreateFile(root.Path() / "build" / "fmus" / "esmini.fmu");

    const auto fmus = FindBundledFmus(root.Path() / "build" / "src", root.Path() / "build" / "fmus");

    ASSERT_EQ(fmus.size(), 1U);
    EXPECT_EQ(fmus[0], root.Path() / "build" / "fmus" / "esmini.fmu");
}

}  // namespace
}  // namespace vecosim::platform
