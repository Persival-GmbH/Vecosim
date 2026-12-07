// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_REPORT_LOG_LOCATION_H_
#define VECOSIM_REPORT_LOG_LOCATION_H_

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>

namespace vecosim::report {

/// Looks up an environment variable; returns nullptr if it is not set.
using EnvironmentLookup = std::function<const char*(const char*)>;

/// Number of session log files kept by default.
constexpr std::size_t kDefaultKeptLogFiles = 20;

/**
 * @brief Returns the platform's standard log directory.
 *
 * Linux: `$XDG_STATE_HOME/vecosim/logs`, default `~/.local/state/vecosim/logs`.
 * Windows: `%LOCALAPPDATA%\Vecosim\logs`.
 *
 * @param lookup Environment lookup, replaceable for tests.
 * @return The directory; empty if neither the state directory nor the home directory is known.
 */
std::filesystem::path DefaultLogDirectory(const EnvironmentLookup& lookup);

/**
 * @brief Returns the file name of a session log, e.g. `vecosim_20261020T143000Z.log`.
 * @param session_start Start time of the session.
 * @return The file name.
 */
std::string LogFileName(std::chrono::system_clock::time_point session_start);

/**
 * @brief Returns the log file of an engine process that a GUI session started: next to the
 * session log, named after it, e.g. `vecosim_20261020T143000Z_engine3.log`, so the pair is easy to attach to a bug
 * report and is removed together (RemoveOldLogFiles()).
 * @param session_log The GUI's session log.
 * @param run Number of the run in the session, from 1.
 * @return The engine's log file.
 */
std::filesystem::path EngineLogPath(const std::filesystem::path& session_log, std::size_t run);

/**
 * @brief Deletes the oldest session logs in a directory, keeping the newest ones.
 *
 * Only files named `vecosim_*.log` are considered; their names sort chronologically. The logs of the engine processes
 * of a session (EngineLogPath()) do not count, and are deleted together with their session log.
 *
 * @param directory The log directory.
 * @param keep_count Number of newest session logs to keep.
 */
void RemoveOldLogFiles(const std::filesystem::path& directory, std::size_t keep_count);

}  // namespace vecosim::report

#endif  // VECOSIM_REPORT_LOG_LOCATION_H_
