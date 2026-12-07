// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/log_file_sink.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace vecosim::report {

namespace {

std::string CurrentUtcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    std::tm utc {};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    std::ostringstream stream;
    stream << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.' << std::setw(3) << std::setfill('0') << milliseconds << 'Z';
    return stream.str();
}

}  // namespace

LogFileSink::LogFileSink(const std::filesystem::path& path, const std::vector<std::string>& header_lines) {
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
    }
    file_.open(path, std::ios::out | std::ios::trunc);
    if (!file_.is_open()) {
        throw std::runtime_error("Cannot create log file " + path.string());
    }
    for (const auto& line : header_lines) {
        file_ << line << '\n';
    }
    file_ << '\n';
    file_.flush();
}

void LogFileSink::OnReport(const Report& report, const std::size_t occurrences) {
    const std::string line = CurrentUtcTimestamp() + ' ' + FormatReport(report, occurrences);
    const std::lock_guard lock(mutex_);
    // Flushed per line, so the log survives a crash.
    file_ << line << '\n' << std::flush;
}

std::string LogFileSink::FormatReport(const Report& report, const std::size_t occurrences) {
    std::string line = "[" + std::string(ToString(report.severity)) + "] ";
    if (!report.source.empty()) {
        line += report.source + ": ";
    }
    line += report.message;
    if (!report.hint.empty()) {
        line += " Hint: " + report.hint;
    }
    if (occurrences > 1) {
        line += " (occurred " + std::to_string(occurrences) + " times)";
    }
    return line;
}

}  // namespace vecosim::report
