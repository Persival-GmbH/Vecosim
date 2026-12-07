// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/session_log.h"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <system_error>

#include "report/log_file_sink.h"

namespace vecosim::report {

namespace {

/// Highest counter appended to a log file name.
constexpr int kMaximumNameCounter = 100;

// Creates the file only if it does not exist yet, atomically, so that two sessions never share a log.
bool CreateNewFile(const std::filesystem::path& path) {
#ifdef _WIN32
    std::FILE* file = _wfopen(path.c_str(), L"wx");
#else
    std::FILE* file = std::fopen(path.c_str(), "wx");
#endif
    if (file == nullptr) {
        return false;
    }
    std::fclose(file);
    return true;
}

// Creates `vecosim_<time>.log`, or `vecosim_<time>_<n>.log` if another session (e.g. a parallel CI job) started in the
// same second; the counter keeps the names in chronological order. Empty if no name is free.
std::filesystem::path CreateUnusedLog(const std::filesystem::path& directory, const std::string& file_name) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    const std::string stem = std::filesystem::path(file_name).stem().string();
    for (int counter = 1; counter <= kMaximumNameCounter; ++counter) {
        const std::filesystem::path candidate = directory / (counter == 1 ? file_name : stem + "_" + std::to_string(counter) + ".log");
        if (CreateNewFile(candidate)) {
            return candidate;
        }
    }
    return {};
}

}  // namespace

SessionLog AddSessionLog(Reporter& reporter, const std::filesystem::path& requested, const std::vector<std::string>& header_lines, const EnvironmentLookup& lookup,
                         const std::chrono::system_clock::time_point session_start) {
    std::filesystem::path path = requested;
    if (path.empty()) {
        const std::filesystem::path directory = DefaultLogDirectory(lookup);
        if (directory.empty()) {
            return {{}, "No log directory found (neither the state nor the home directory is set); no log file is written."};
        }
        RemoveOldLogFiles(directory, kDefaultKeptLogFiles - 1);
        path = CreateUnusedLog(directory, LogFileName(session_start));
        if (path.empty()) {
            return {{}, "No new log file can be created in " + directory.u8string() + "."};
        }
    }
    try {
        reporter.AddSink(std::make_shared<LogFileSink>(path, header_lines));
    } catch (const std::runtime_error& error) {
        return {{}, error.what()};
    }
    std::error_code error;
    std::filesystem::path absolute_path = std::filesystem::absolute(path, error);
    return {error ? path : std::move(absolute_path), {}};
}

}  // namespace vecosim::report
