// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/example_trace.h"

#include <fstream>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::platform {
namespace {

void CreateExampleTrace(const std::filesystem::path& examples) {
    const auto trace = examples / std::filesystem::u8path(kExampleTraceFile);
    std::filesystem::create_directories(trace.parent_path());
    std::ofstream(trace) << "trace";
}

TEST(ExampleTraceTest, ListsInstalledLayoutsBeforeSourceTree) {
    const auto candidates = ExampleDirectoryCandidates("/usr/bin", "/src/vecosim/examples");

    ASSERT_EQ(candidates.size(), 3U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/usr/share/vecosim/examples"));
    EXPECT_EQ(candidates[1], std::filesystem::path("/usr/bin/examples"));
    EXPECT_EQ(candidates[2], std::filesystem::path("/src/vecosim/examples"));
}

TEST(ExampleTraceTest, OmitsUnknownSourceTree) { EXPECT_EQ(ExampleDirectoryCandidates("/usr/bin", "").size(), 2U); }

TEST(ExampleTraceTest, FindsInstalledLinuxLayoutFirst) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "bin");
    CreateExampleTrace(root.Path() / "share" / "vecosim" / "examples");
    CreateExampleTrace(root.Path() / "source_examples");

    EXPECT_EQ(FindExampleTrace(root.Path() / "bin", root.Path() / "source_examples"), root.Path() / "share" / "vecosim" / "examples" / std::filesystem::u8path(kExampleTraceFile));
}

TEST(ExampleTraceTest, FindsWindowsLayout) {
    const test::TempDirectory root;
    CreateExampleTrace(root.Path() / "examples");

    EXPECT_EQ(FindExampleTrace(root.Path(), ""), root.Path() / "examples" / std::filesystem::u8path(kExampleTraceFile));
}

TEST(ExampleTraceTest, SkipsExamplesFolderWithoutTrace) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "build" / "examples");
    CreateExampleTrace(root.Path() / "examples");

    EXPECT_EQ(FindExampleTrace(root.Path() / "build", root.Path() / "examples"), root.Path() / "examples" / std::filesystem::u8path(kExampleTraceFile));
}

TEST(ExampleTraceTest, ReturnsEmptyPathIfNothingExists) {
    const test::TempDirectory root;
    EXPECT_TRUE(FindExampleTrace(root.Path() / "bin", root.Path() / "examples").empty());
}

}  // namespace
}  // namespace vecosim::platform
