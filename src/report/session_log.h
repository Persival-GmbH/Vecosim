// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_REPORT_SESSION_LOG_H_
#define VECOSIM_REPORT_SESSION_LOG_H_

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "report/log_location.h"
#include "report/reporter.h"

namespace vecosim::report {

/// Result of AddSessionLog().
struct SessionLog {
    std::filesystem::path path;  ///< The log file, absolute if possible; empty if no log file is written.
    std::string problem;         ///< Why no log file is written; empty on success.
};

/**
 * @brief Creates the log file of a session and registers it with the reporter, for the GUI and for
 * `vecosim-cli` alike.
 *
 * Without a requested file, the log goes to a new file in the standard location (DefaultLogDirectory(), named by
 * LogFileName()); the oldest session logs there are removed, so that kDefaultKeptLogFiles remain with the new one. If a
 * file of that name exists already (another session started in the same second), a counter is appended to the name.
 *
 * @param reporter Receives the log file sink.
 * @param requested The log file given on the command line; empty for the standard location. An existing file is
 *        overwritten.
 * @param header_lines Lines at the top of the file, e.g. the version.
 * @param lookup Environment lookup for the standard location.
 * @param session_start Start time of the session, for the file name.
 * @return The log file, or the reason why there is none (the log directory is unknown or the file cannot be created).
 */
SessionLog AddSessionLog(Reporter& reporter, const std::filesystem::path& requested, const std::vector<std::string>& header_lines, const EnvironmentLookup& lookup,
                         std::chrono::system_clock::time_point session_start);

}  // namespace vecosim::report

#endif  // VECOSIM_REPORT_SESSION_LOG_H_
