// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_CRASH_REPORT_H_
#define VECOSIM_LINK_CRASH_REPORT_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "report/report.h"

namespace vecosim::link {

/// The crash line the engine's crash handler writes to stderr and its log, split into its parts.
struct CrashLine {
    std::string message;  ///< E.g. "sensor: fmi2DoStep at t = 0.2 s crashed (signal SIGSEGV)".
    std::string hint;     ///< The handler's hint, without "Hint: "; may be empty.
};

/**
 * @brief Finds the crash line in the engine's stderr or log: the last line that starts with "[Error] " and
 * says " crashed (".
 * @param text The captured stderr, or the end of the engine log.
 * @return The line, or no value if the text has none.
 */
std::optional<CrashLine> FindCrashLine(std::string_view text);

/// How the engine process ended.
struct EngineExit {
    int exit_code = 0;     ///< The exit code; on Windows, the exception code of a crash.
    bool crashed = false;  ///< Whether it ended by a signal or an exception rather than by exiting.
};

/**
 * @brief The Error the GUI reports when the engine ended without saying Finished.
 * @param crash_line The crash line from stderr or the engine log, if any.
 * @param exit How the process ended; used when there is no crash line.
 * @param engine_log The engine's log file; empty if it writes none.
 * @return An Error with source "engine", the crash line or the exit code, and a hint that names the log.
 */
report::Report EngineCrashReport(const std::optional<CrashLine>& crash_line, const EngineExit& exit, const std::filesystem::path& engine_log);

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_CRASH_REPORT_H_
