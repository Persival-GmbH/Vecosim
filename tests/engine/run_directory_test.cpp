// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/run_directory.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::engine {
namespace {

constexpr std::uint64_t kDeadProcess = 4'000'001;
constexpr std::uint64_t kLiveProcess = 4'000'002;

class RunDirectoryTest : public ::testing::Test {
   protected:
    // A run folder with an owner file holding the given text (none if empty).
    [[nodiscard]] std::filesystem::path Folder(const std::string& name, const std::string& owner) const {
        const std::filesystem::path folder = temp_.Path() / name;
        std::filesystem::create_directories(folder / "0_camera");
        std::ofstream(folder / "0_camera" / "model.so") << "binary";
        if (!owner.empty()) {
            std::ofstream(folder / kRunDirectoryOwnerFile) << owner;
        }
        return folder;
    }

    [[nodiscard]] StaleRunDirectories Sweep(const std::filesystem::file_time_type now) const {
        return RemoveStaleRunDirectories(temp_.Path(), [](const std::uint64_t process) { return process == kLiveProcess; }, now);
    }

    [[nodiscard]] static std::filesystem::file_time_type Now() { return std::filesystem::file_time_type::clock::now(); }

    test::TempDirectory temp_;
};

TEST_F(RunDirectoryTest, CreatesUniqueFoldersOwnedByThisProcess) {
    const std::filesystem::path first = CreateRunDirectory(temp_.Path() / "tmp");
    const std::filesystem::path second = CreateRunDirectory(temp_.Path() / "tmp");

    EXPECT_NE(first, second);
    EXPECT_EQ(first.filename().u8string().rfind(kRunDirectoryPrefix, 0), 0U);
    std::ifstream owner(first / kRunDirectoryOwnerFile);
    std::uint64_t process = 0;
    ASSERT_TRUE(owner >> process);
    EXPECT_EQ(process, CurrentProcessId());
}

TEST_F(RunDirectoryTest, RemovesFoldersOfProcessesThatAreGone) {
    const auto dead = Folder("vecosim-run-1", std::to_string(kDeadProcess));
    const auto live = Folder("vecosim-run-2", std::to_string(kLiveProcess));

    const StaleRunDirectories result = Sweep(Now());

    EXPECT_FALSE(std::filesystem::exists(dead));
    EXPECT_TRUE(std::filesystem::exists(live));
    ASSERT_EQ(result.removed.size(), 1U);
    EXPECT_EQ(result.removed.front(), dead);
    EXPECT_TRUE(result.remaining.empty());
}

TEST_F(RunDirectoryTest, KeepsTheFoldersOfThisProcess) {
    const auto own = Folder("vecosim-run-3", std::to_string(CurrentProcessId()));
    static_cast<void>(RemoveStaleRunDirectories(temp_.Path(), [](std::uint64_t /*process*/) { return false; }, Now()));
    EXPECT_TRUE(std::filesystem::exists(own));
}

TEST_F(RunDirectoryTest, RemovesFoldersWithoutOwnerOnlyWhenOld) {
    const auto unowned = Folder("vecosim-run-4", "");
    const auto garbled = Folder("vecosim-run-5", "not a number");

    static_cast<void>(Sweep(Now()));
    EXPECT_TRUE(std::filesystem::exists(unowned)) << "a young folder may belong to a run that is just starting";
    EXPECT_TRUE(std::filesystem::exists(garbled));

    static_cast<void>(Sweep(Now() + kUnownedRunDirectoryAge + std::chrono::hours(1)));
    EXPECT_FALSE(std::filesystem::exists(unowned));
    EXPECT_FALSE(std::filesystem::exists(garbled));
}

TEST_F(RunDirectoryTest, LeavesEverythingElseAlone) {
    const auto other = Folder("other-run-1", std::to_string(kDeadProcess));
    std::ofstream(temp_.Path() / "vecosim-run-file") << "a file, not a folder";
    const auto live = Folder("vecosim-run-6", std::to_string(kLiveProcess));
    std::error_code error;
    std::filesystem::create_directory_symlink(other, temp_.Path() / "vecosim-run-7", error);

    static_cast<void>(Sweep(Now() + kUnownedRunDirectoryAge * 2));

    EXPECT_TRUE(std::filesystem::exists(other / kRunDirectoryOwnerFile));
    EXPECT_TRUE(std::filesystem::exists(temp_.Path() / "vecosim-run-file"));
    EXPECT_TRUE(std::filesystem::exists(live)) << "a running process keeps its folder at any age";
    if (!error) {
        EXPECT_TRUE(std::filesystem::is_symlink(temp_.Path() / "vecosim-run-7"));
    }
}

TEST_F(RunDirectoryTest, AMissingParentIsNoError) {
    const StaleRunDirectories result = RemoveStaleRunDirectories(temp_.Path() / "missing", [](std::uint64_t /*process*/) { return false; }, Now());
    EXPECT_TRUE(result.removed.empty());
    EXPECT_TRUE(result.remaining.empty());
}

TEST(ProcessTest, TheCurrentProcessRuns) {
    EXPECT_TRUE(IsProcessRunning(CurrentProcessId()));
    EXPECT_FALSE(IsProcessRunning(0x7FFFFFFFFFFFFFFFULL));
}

}  // namespace
}  // namespace vecosim::engine
