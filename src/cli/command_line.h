// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_COMMAND_LINE_H_
#define VECOSIM_CLI_COMMAND_LINE_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "cosim/rational.h"
#include "cosim/run_settings.h"
#include "report/report.h"

namespace vecosim::cli {

/// What `vecosim-cli` is asked to do.
enum class Command : std::uint8_t {
    kRun,      ///< `run <system.ssd>`: run a system headless.
    kServe,    ///< `serve <system.ssd>`: run a system as the engine process of the GUI.
    kHelp,     ///< `--help`: print the usage.
    kVersion,  ///< `--version`: print the version.
};

/// How much is written to the console; the log file always gets everything.
enum class Verbosity : std::uint8_t {
    kQuiet,    ///< `--quiet`: errors only.
    kNormal,   ///< Infos, warnings and errors.
    kVerbose,  ///< `--verbose`: as normal, plus the debug log messages of the FMUs.
};

/// The options of one call of `vecosim-cli`.
struct CommandLine {
    Command command = Command::kHelp;                 ///< The command.
    std::filesystem::path system;                     ///< `run`, `serve`: the SSD file.
    std::optional<cosim::Rational> end_time;          ///< `--end-time`: overrides the system's stop time.
    std::optional<cosim::PacingMode> pacing;          ///< `--pacing`: overrides the headless default Unlimited.
    std::optional<cosim::ExecutionMode> execution;    ///< `--execution`: overrides the system's execution mode.
    std::optional<std::filesystem::path> output_dir;  ///< `--output-dir`: folder of all trace writers.
    std::optional<std::filesystem::path> log_file;    ///< `--log-file`: log file instead of the standard location.
    Verbosity verbosity = Verbosity::kNormal;         ///< `--quiet` / `--verbose`.
    std::string control_endpoint;                     ///< `serve --control`: the GUI's control socket, `tcp://127.0.0.1:<port>`.
    std::string data_endpoint;                        ///< `serve --data`: the GUI's data socket, `tcp://127.0.0.1:<port>`.
    std::optional<std::uint64_t> parent_pid;          ///< `serve --parent-pid` (required): the GUI's process; the run stops when it ends.
};

/// Result of ParseCommandLine(): the options, or a usage error.
struct ParseResult {
    std::optional<CommandLine> command_line;  ///< The options; none on a usage error.
    report::Report error;                     ///< The usage error with a hint; only set without options.
};

/// Source of the reports about the command line.
inline constexpr const char* kCommandLineSource = "command line";

/**
 * @brief Parses the arguments of `vecosim-cli` (without the program name).
 *
 * Grammar: `run <system.ssd> [options]`, `serve <system.ssd> --control <endpoint> --data <endpoint> [options]`, `--help`
 * (also `-h`, anywhere) or `--version`. Options take their value as the next argument or after `=` (`--end-time 2`,
 * `--end-time=2`); `--` ends the options. Paths are UTF-8. `serve` accepts the options of `run` and `--control`,
 * `--data` (loopback TCP endpoints only) and `--parent-pid`, all three required.
 *
 * @param arguments The arguments, UTF-8.
 * @return The options, or an Error report with a hint.
 */
ParseResult ParseCommandLine(const std::vector<std::string>& arguments);

/// @return The usage text printed by `--help`.
std::string HelpText();

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_COMMAND_LINE_H_
