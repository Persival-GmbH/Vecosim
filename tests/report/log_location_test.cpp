// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/log_location.h"

#include <fstream>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::report {
namespace {

EnvironmentLookup FakeEnvironment(const std::map<std::string, std::string>& variables) {
    return [variables](const char* name) -> const char* {
        const auto it = variables.find(name);
        return it == variables.end() ? nullptr : it->second.c_str();
    };
}

#ifndef _WIN32
TEST(LogLocationTest, UsesXdgStateHome) {
    EXPECT_EQ(DefaultLogDirectory(FakeEnvironment({{"XDG_STATE_HOME", "/state"}, {"HOME", "/home/user"}})), std::filesystem::path("/state/vecosim/logs"));
}

TEST(LogLocationTest, FallsBackToHome) {
    EXPECT_EQ(DefaultLogDirectory(FakeEnvironment({{"XDG_STATE_HOME", ""}, {"HOME", "/home/user"}})), std::filesystem::path("/home/user/.local/state/vecosim/logs"));
}
#endif

TEST(LogLocationTest, IsEmptyWithoutEnvironment) { EXPECT_TRUE(DefaultLogDirectory(FakeEnvironment({})).empty()); }

TEST(LogLocationTest, NamesFileAfterSessionStartInUtc) {
    const auto start = std::chrono::system_clock::from_time_t(1'792'500'000);  // 2026-10-20T12:40:00Z

    EXPECT_EQ(LogFileName(start), "vecosim_20261020T124000Z.log");
}

TEST(LogLocationTest, RemovesOldestSessionLogsOnly) {
    const test::TempDirectory directory;
    for (const char* name : {"vecosim_20261001T000000Z.log", "vecosim_20261002T000000Z.log", "vecosim_20261003T000000Z.log", "other.log"}) {
        std::ofstream(directory.Path() / name) << "log";
    }

    RemoveOldLogFiles(directory.Path(), 2);

    EXPECT_FALSE(std::filesystem::exists(directory.Path() / "vecosim_20261001T000000Z.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261002T000000Z.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261003T000000Z.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "other.log"));
}

TEST(LogLocationTest, NamesEngineLogsAfterTheSessionLog) {
    EXPECT_EQ(EngineLogPath("/logs/vecosim_20261020T124000Z.log", 3), std::filesystem::path("/logs/vecosim_20261020T124000Z_engine3.log"));
    EXPECT_EQ(EngineLogPath("/logs/vecosim_20261020T124000Z_2.log", 1), std::filesystem::path("/logs/vecosim_20261020T124000Z_2_engine1.log"));
}

TEST(LogLocationTest, RemovesEngineLogsWithTheirSessionLog) {
    // Engine logs do not count, and go with their session.
    const test::TempDirectory directory;
    for (const char* name : {"vecosim_20261001T000000Z.log", "vecosim_20261001T000000Z_engine1.log", "vecosim_20261001T000000Z_engine2.log", "vecosim_20261002T000000Z.log",
                             "vecosim_20261002T000000Z_engine1.log", "vecosim_20261002T000000Z_engine10.log", "vecosim_20261003T000000Z_enginex.log"}) {
        std::ofstream(directory.Path() / name) << "log";
    }

    RemoveOldLogFiles(directory.Path(), 2);

    EXPECT_FALSE(std::filesystem::exists(directory.Path() / "vecosim_20261001T000000Z.log"));
    EXPECT_FALSE(std::filesystem::exists(directory.Path() / "vecosim_20261001T000000Z_engine1.log"));
    EXPECT_FALSE(std::filesystem::exists(directory.Path() / "vecosim_20261001T000000Z_engine2.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261002T000000Z.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261002T000000Z_engine1.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261002T000000Z_engine10.log"));
    EXPECT_TRUE(std::filesystem::exists(directory.Path() / "vecosim_20261003T000000Z_enginex.log")) << "a session log of its own";
}

TEST(LogLocationTest, IgnoresMissingDirectory) { EXPECT_NO_THROW(RemoveOldLogFiles("/nonexistent/vecosim/logs", 1)); }

}  // namespace
}  // namespace vecosim::report
