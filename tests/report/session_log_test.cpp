// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/session_log.h"

#include <fstream>
#include <iterator>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::report {
namespace {

const auto kStart = std::chrono::system_clock::from_time_t(1'792'500'000);  // 2026-10-20T12:40:00Z

EnvironmentLookup FakeEnvironment(const std::map<std::string, std::string>& variables) {
    return [variables](const char* name) -> const char* {
        const auto it = variables.find(name);
        return it == variables.end() ? nullptr : it->second.c_str();
    };
}

EnvironmentLookup StateIn(const std::filesystem::path& folder) {
#ifdef _WIN32
    return FakeEnvironment({{"LOCALAPPDATA", folder.string()}});
#else
    return FakeEnvironment({{"XDG_STATE_HOME", folder.string()}});
#endif
}

std::filesystem::path LogFolder(const std::filesystem::path& state) {
#ifdef _WIN32
    return state / "Vecosim" / "logs";
#else
    return state / "vecosim" / "logs";
#endif
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

TEST(SessionLogTest, WritesTheRequestedFileWithHeaderAndReports) {
    const test::TempDirectory directory;
    Reporter reporter;

    const SessionLog log = AddSessionLog(reporter, directory.Path() / "run.log", {"Vecosim version: 1.2.3"}, FakeEnvironment({}), kStart);
    reporter.Submit({Severity::kWarning, "sensor", "is odd", "Look at it."});

    ASSERT_TRUE(log.problem.empty());
    EXPECT_EQ(log.path, std::filesystem::absolute(directory.Path() / "run.log"));
    const std::string text = Read(log.path);
    EXPECT_NE(text.find("Vecosim version: 1.2.3"), std::string::npos);
    EXPECT_NE(text.find("[Warning] sensor: is odd Hint: Look at it."), std::string::npos);
}

TEST(SessionLogTest, UsesTheStandardFolderAndKeepsTheNewestLogs) {
    const test::TempDirectory directory;
    const auto folder = LogFolder(directory.Path());
    std::filesystem::create_directories(folder);
    for (int day = 1; day <= static_cast<int>(kDefaultKeptLogFiles) + 5; ++day) {
        std::ofstream(folder / ("vecosim_202610" + std::string(day < 10 ? "0" : "") + std::to_string(day) + "T000000Z.log")) << "old";
    }
    Reporter reporter;

    const SessionLog log = AddSessionLog(reporter, {}, {}, StateIn(directory.Path()), kStart);

    EXPECT_EQ(log.path.filename(), "vecosim_20261020T124000Z.log");
    std::size_t count = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) {
        ++count;
    }
    EXPECT_EQ(count, kDefaultKeptLogFiles);
}

TEST(SessionLogTest, TwoSessionsInTheSameSecondGetTwoFiles) {
    const test::TempDirectory directory;
    Reporter first;
    Reporter second;

    const SessionLog one = AddSessionLog(first, {}, {}, StateIn(directory.Path()), kStart);
    const SessionLog two = AddSessionLog(second, {}, {}, StateIn(directory.Path()), kStart);

    EXPECT_EQ(one.path.filename(), "vecosim_20261020T124000Z.log");
    EXPECT_EQ(two.path.filename(), "vecosim_20261020T124000Z_2.log");
}

TEST(SessionLogTest, ExplainsWhyThereIsNoLog) {
    const test::TempDirectory directory;
    Reporter reporter;

    const SessionLog unknown = AddSessionLog(reporter, {}, {}, FakeEnvironment({}), kStart);
    EXPECT_TRUE(unknown.path.empty());
    EXPECT_NE(unknown.problem.find("No log directory"), std::string::npos);

    std::ofstream(directory.Path() / "file") << "not a folder";
    const SessionLog unwritable = AddSessionLog(reporter, directory.Path() / "file" / "run.log", {}, FakeEnvironment({}), kStart);
    EXPECT_TRUE(unwritable.path.empty());
    EXPECT_FALSE(unwritable.problem.empty());
}

}  // namespace
}  // namespace vecosim::report
