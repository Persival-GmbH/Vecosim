// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_RUN_COMMON_H_
#define VECOSIM_CLI_RUN_COMMON_H_

#include <filesystem>
#include <string>
#include <vector>

#include "cli/cli_app.h"
#include "cli/command_line.h"
#include "cosim/simulation.h"
#include "engine/system_runner.h"
#include "report/reporter.h"

/**
 * @brief What `run` and `serve` share: the log, the clean-up of stale run folders, the engine options and the report at
 * the end of a run.
 */
namespace vecosim::cli {

/// @return The lowest severity printed to the console for a verbosity.
report::Severity MinimumSeverity(Verbosity verbosity);

/**
 * @brief Opens the log file of a run with the header for bug reports, installs the crash
 * handler with it if the environment asks for it, and reports where the log is.
 * @param reporter Receives the log file sink and the report.
 * @param command_line The options; `--log-file` and the system.
 * @param arguments The arguments, for the header.
 * @param environment The environment.
 * @return The log file; empty if none is written.
 */
std::filesystem::path OpenRunLog(report::Reporter& reporter, const CommandLine& command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment);

/// @return The folder for the runs' temporary folders: the environment's, else the system's; empty if unknown.
std::filesystem::path TemporaryDirectory(const CliEnvironment& environment);

/**
 * @brief Removes the temporary folders of earlier runs that crashed or were killed, only those that are certainly
 * stale, and reports what was removed or remains.
 * @param reporter Receives the reports.
 * @param environment The environment, for the temporary folder.
 */
void RemoveStaleRunDirectories(report::Reporter& reporter, const CliEnvironment& environment);

/**
 * @brief The engine options of a run from the command line.
 * @param command_line The options.
 * @param environment The environment, for the temporary folder.
 * @param headless True for `run`, false for `serve`.
 * @return The options.
 */
engine::EngineOptions EngineOptionsOf(const CommandLine& command_line, const CliEnvironment& environment, bool headless);

/**
 * @brief Reports how a run ended: Info for a completed or interrupted run, Error for a failed one.
 * @param reporter Receives the report.
 * @param name The system's name, the source.
 * @param result How the run ended.
 * @return The exit code (ExitCodeOf()).
 */
int ReportRunEnd(report::Reporter& reporter, const std::string& name, cosim::RunResult result);

/**
 * @brief Submits a report and swallows an exception (out of memory), for catch blocks of functions that must not throw.
 * @param reporter Receives the report.
 * @param report The report.
 */
void SubmitNoThrow(report::Reporter& reporter, const report::Report& report) noexcept;

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_RUN_COMMON_H_
