// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/engine_executable.h"

#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::platform {
namespace {

void CreateFile(const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << "engine";
}

// No environment variable is set.
const char* NoEnvironment(const char* /*name*/) { return nullptr; }

TEST(EngineExecutableTest, ListsTheFolderOfTheGuiThenItsBinFolderThenTheBuildTree) {
    const std::filesystem::path name = EngineExecutableName();
    const auto candidates = EngineExecutableCandidates("/opt/vecosim", "/build/src/cli/vecosim-cli");

    ASSERT_EQ(candidates.size(), 3U);
    EXPECT_EQ(candidates[0], std::filesystem::path("/opt/vecosim") / name);
    EXPECT_EQ(candidates[1], std::filesystem::path("/opt/vecosim/bin") / name);
    EXPECT_EQ(candidates[2], std::filesystem::path("/build/src/cli/vecosim-cli"));
}

TEST(EngineExecutableTest, OmitsAnUnknownBuildTree) { EXPECT_EQ(EngineExecutableCandidates("/usr/bin", "").size(), 2U); }

TEST(EngineExecutableTest, NameHasThePlatformsExtension) {
#ifdef _WIN32
    EXPECT_EQ(EngineExecutableName(), std::filesystem::path("vecosim-cli.exe"));
#else
    EXPECT_EQ(EngineExecutableName(), std::filesystem::path("vecosim-cli"));
#endif
}

TEST(EngineExecutableTest, FindsTheEngineNextToTheGuiOnLinuxInstalls) {
    const test::TempDirectory root;
    CreateFile(root.Path() / "usr" / "bin" / EngineExecutableName());
    CreateFile(root.Path() / "build" / "vecosim-cli");

    EXPECT_EQ(FindEngineExecutable(root.Path() / "usr" / "bin", root.Path() / "build" / "vecosim-cli", NoEnvironment), root.Path() / "usr" / "bin" / EngineExecutableName());
}

TEST(EngineExecutableTest, FindsTheEngineInTheBinFolderOnWindowsInstalls) {
    const test::TempDirectory root;
    CreateFile(root.Path() / "Vecosim" / "bin" / EngineExecutableName());

    EXPECT_EQ(FindEngineExecutable(root.Path() / "Vecosim", "", NoEnvironment), root.Path() / "Vecosim" / "bin" / EngineExecutableName());
}

TEST(EngineExecutableTest, FallsBackToTheBuildTree) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / "gui");
    CreateFile(root.Path() / "cli" / "vecosim-cli");

    EXPECT_EQ(FindEngineExecutable(root.Path() / "gui", root.Path() / "cli" / "vecosim-cli", NoEnvironment), root.Path() / "cli" / "vecosim-cli");
}

TEST(EngineExecutableTest, ReturnsNothingIfNoCandidateExists) {
    const test::TempDirectory root;

    EXPECT_TRUE(FindEngineExecutable(root.Path(), root.Path() / "missing", NoEnvironment).empty());
}

TEST(EngineExecutableTest, IgnoresFolders) {
    const test::TempDirectory root;
    std::filesystem::create_directories(root.Path() / EngineExecutableName());

    EXPECT_TRUE(FindEngineExecutable(root.Path(), "", NoEnvironment).empty());
}

TEST(EngineExecutableTest, NeverSearchesThePath) {
    const test::TempDirectory root;
    CreateFile(root.Path() / "path" / EngineExecutableName());
    const std::string path = (root.Path() / "path").u8string();
    const auto lookup = [&path](const char* name) { return std::string(name) == "PATH" ? path.c_str() : nullptr; };

    EXPECT_TRUE(FindEngineExecutable(root.Path() / "gui", "", lookup).empty());
}

TEST(EngineExecutableTest, TheEnvironmentOverrideComesFirst) {
    const test::TempDirectory root;
    CreateFile(root.Path() / EngineExecutableName());
    CreateFile(root.Path() / "custom" / "engine");
    const std::string custom = (root.Path() / "custom" / "engine").u8string();
    const auto lookup = [&custom](const char* name) { return std::string(name) == kEngineVariable ? custom.c_str() : nullptr; };

    EXPECT_EQ(FindEngineExecutable(root.Path(), "", lookup), root.Path() / "custom" / "engine");
}

TEST(EngineExecutableTest, AMissingOverrideFindsNothingInsteadOfFallingBack) {
    const test::TempDirectory root;
    CreateFile(root.Path() / EngineExecutableName());
    const std::string missing = (root.Path() / "missing").u8string();
    const auto lookup = [&missing](const char* name) { return std::string(name) == kEngineVariable ? missing.c_str() : nullptr; };

    EXPECT_TRUE(FindEngineExecutable(root.Path(), "", lookup).empty());
}

TEST(EngineExecutableTest, AnEmptyOverrideIsIgnored) {
    const test::TempDirectory root;
    CreateFile(root.Path() / EngineExecutableName());
    const auto lookup = [](const char* name) { return std::string(name) == kEngineVariable ? "" : nullptr; };

    EXPECT_EQ(FindEngineExecutable(root.Path(), "", lookup), root.Path() / EngineExecutableName());
}

}  // namespace
}  // namespace vecosim::platform
