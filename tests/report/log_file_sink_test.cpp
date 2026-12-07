// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/log_file_sink.h"

#include <fstream>
#include <sstream>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::report {
namespace {

std::string ReadFile(const std::filesystem::path& path) {
    const std::ifstream file(path);
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

TEST(LogFileSinkTest, WritesHeaderAndReports) {
    const test::TempDirectory directory;
    const auto path = directory.Path() / "logs" / "session.log";
    {
        LogFileSink sink(path, {"Vecosim version: 0.1.0", "Qt version: 6.12.0"});
        sink.OnReport({Severity::kError, "trace.osi", "Cannot read frame 3.", "The trace is damaged."}, 1);
    }

    const std::string content = ReadFile(path);
    EXPECT_EQ(content.rfind("Vecosim version: 0.1.0\nQt version: 6.12.0\n\n", 0), 0U);
    EXPECT_NE(content.find("[Error] trace.osi: Cannot read frame 3. Hint: The trace is damaged.\n"), std::string::npos);
}

TEST(LogFileSinkTest, FormatsRepeatSummary) {
    const std::string line = LogFileSink::FormatReport({Severity::kWarning, "car.xoma", "Model not found.", ""}, 42);

    EXPECT_EQ(line, "[Warning] car.xoma: Model not found. (occurred 42 times)");
}

TEST(LogFileSinkTest, OmitsEmptySourceAndHint) { EXPECT_EQ(LogFileSink::FormatReport({Severity::kInfo, "", "Started.", ""}, 1), "[Info] Started."); }

TEST(LogFileSinkTest, ThrowsIfFileCannotBeCreated) {
    const test::TempDirectory directory;
    // A directory with the name of the log file blocks its creation.
    std::filesystem::create_directories(directory.Path() / "blocked.log");

    EXPECT_THROW(LogFileSink(directory.Path() / "blocked.log", {}), std::runtime_error);
}

}  // namespace
}  // namespace vecosim::report
