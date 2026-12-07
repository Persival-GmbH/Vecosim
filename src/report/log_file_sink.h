// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_REPORT_LOG_FILE_SINK_H_
#define VECOSIM_REPORT_LOG_FILE_SINK_H_

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "report/report.h"

namespace vecosim::report {

/**
 * @brief Writes all reports to a log file.
 *
 * The file starts with header lines for bug reports. Each report is written as one line with a UTC
 * timestamp, the severity, the source, the message and the hint. Thread-safe.
 */
class LogFileSink final : public ReportSink {
   public:
    /**
     * @brief Creates the log file (and its directory) and writes the header.
     * @param path Path of the log file; an existing file is overwritten.
     * @param header_lines Lines written at the top of the file, e.g. "Vecosim version: 0.1.0".
     * @throws std::runtime_error if the file cannot be created.
     */
    LogFileSink(const std::filesystem::path& path, const std::vector<std::string>& header_lines);

    /**
     * @brief Writes one line for the report.
     * @param report The report.
     * @param occurrences Number of occurrences; values above 1 are written as a repeat summary.
     */
    void OnReport(const Report& report, std::size_t occurrences) override;

    /**
     * @brief Formats a report as one log line without the timestamp.
     * @param report The report.
     * @param occurrences Number of occurrences.
     * @return The formatted line, e.g. "[Error] trace.osi: Cannot read frame 3. Hint: ...".
     */
    static std::string FormatReport(const Report& report, std::size_t occurrences);

   private:
    std::mutex mutex_;
    std::ofstream file_;
};

}  // namespace vecosim::report

#endif  // VECOSIM_REPORT_LOG_FILE_SINK_H_
