// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/example_systems.h"

#include <fstream>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::platform {
namespace {

void CreateFile(const std::filesystem::path& file) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << "<ssd/>";
}

TEST(ExampleSystemsTest, ListsInstalledLinuxLayoutBeforeWindowsLayout) {
    const auto candidates = ExampleSystemDirectoryCandidates("/usr/bin", {});

    ASSERT_EQ(candidates.size(), 2U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/usr/share/vecosim/examples"));
    EXPECT_EQ(candidates[1], std::filesystem::path("/usr/bin/examples"));
}

TEST(ExampleSystemsTest, ListsTheBuildTreeFolderLast) {
    const auto candidates = ExampleSystemDirectoryCandidates("/build/src", "/build/examples");

    ASSERT_EQ(candidates.size(), 3U);
    EXPECT_EQ(candidates[2], std::filesystem::path("/build/examples"));
}

TEST(ExampleSystemsTest, MakesTitlesFromNames) {
    EXPECT_EQ(ExampleSystemTitle("two_vehicles"), "Two vehicles");
    EXPECT_EQ(ExampleSystemTitle("two_vehicles_with_lidar"), "Two vehicles with lidar");
    EXPECT_EQ(ExampleSystemTitle("Already"), "Already");
    EXPECT_EQ(ExampleSystemTitle(""), "");
}

TEST(ExampleSystemsTest, FindsNothingWithoutInstalledExamples) {
    const test::TempDirectory root;

    EXPECT_TRUE(FindExampleSystems(root.Path() / "bin", {}).empty());
}

TEST(ExampleSystemsTest, FindsTheSystemsOfTheFirstExamplesFolderSortedByName) {
    const test::TempDirectory root;
    CreateFile(root.Path() / "share" / "vecosim" / "examples" / "systems" / "zeta" / "zeta.ssd");
    CreateFile(root.Path() / "share" / "vecosim" / "examples" / "systems" / "alpha" / "alpha.ssd");
    // A folder without its SSD, and a file of another name, are no example systems.
    std::filesystem::create_directories(root.Path() / "share" / "vecosim" / "examples" / "systems" / "empty");
    CreateFile(root.Path() / "share" / "vecosim" / "examples" / "systems" / "other" / "system.ssd");
    // The build tree comes after the installed layout.
    CreateFile(root.Path() / "build" / "examples" / "systems" / "build_only" / "build_only.ssd");

    const auto examples = FindExampleSystems(root.Path() / "bin", root.Path() / "build" / "examples");

    ASSERT_EQ(examples.size(), 2U);
    EXPECT_EQ(examples[0].name, "alpha");
    EXPECT_EQ(examples[0].title, "Alpha");
    EXPECT_EQ(examples[0].ssd, root.Path() / "share" / "vecosim" / "examples" / "systems" / "alpha" / "alpha.ssd");
    EXPECT_EQ(examples[1].name, "zeta");
}

TEST(ExampleSystemsTest, FindsTheBuildTreeExamplesWithoutInstalledOnes) {
    const test::TempDirectory root;
    // An installed examples folder without systems (an older layout) does not hide the build tree's.
    std::filesystem::create_directories(root.Path() / "bin" / "examples" / "models");
    CreateFile(root.Path() / "build" / "examples" / "systems" / "two_vehicles" / "two_vehicles.ssd");

    const auto examples = FindExampleSystems(root.Path() / "bin", root.Path() / "build" / "examples");

    ASSERT_EQ(examples.size(), 1U);
    EXPECT_EQ(examples[0].name, "two_vehicles");
}

}  // namespace
}  // namespace vecosim::platform
