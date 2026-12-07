// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_CLI_APP_H_
#define VECOSIM_CLI_CLI_APP_H_

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
#include <vector>

#include "cosim/simulation.h"
#include "report/log_location.h"

namespace vecosim::cli {

/// Exit code: the run completed.
inline constexpr int kExitSuccess = 0;
/// Exit code: the run failed, e.g. an FMU returned an error.
inline constexpr int kExitRunFailed = 1;
/// Exit code: usage, configuration or loading error; nothing was run.
inline constexpr int kExitConfigurationError = 2;

/// What RunCommandLine() needs from the process; replaceable for tests.
struct CliEnvironment {
    std::ostream* out = nullptr;                        ///< Console output (stdout): help, version, infos and warnings.
    std::ostream* err = nullptr;                        ///< Console errors (stderr).
    const std::atomic<bool>* stop_requested = nullptr;  ///< Set from any thread to stop the run cleanly.
    report::EnvironmentLookup lookup;                   ///< Environment lookup for the standard log folder.
    /// Folder in which runs create their temporary folders, and in which stale ones are removed; empty: the system's
    /// temporary folder.
    std::filesystem::path temporary_directory;
    /// Installs the crash handler with the log file; process-wide, so only the executable does it.
    bool install_crash_handler = false;
    /// `serve` on Linux: asks the kernel for SIGTERM when the parent process ends (PR_SET_PDEATHSIG), which stops the
    /// run cleanly; process-wide, so only the executable does it.
    bool set_parent_death_signal = false;
    /// `serve`: whether a process runs, for the parent watch; empty: engine::IsProcessRunning().
    std::function<bool(std::uint64_t)> is_process_running;
    /// `serve`: ends the process at once, when the GUI is gone and the run does not stop (an FMU hangs); empty: std::_Exit().
    std::function<void(int)> hard_exit;
};

/**
 * @brief Maps how a run ended to the exit code.
 * @param result How the run ended.
 * @return kExitSuccess, kExitRunFailed or kExitInterrupted.
 */
int ExitCodeOf(cosim::RunResult result);

/**
 * @brief Does what `vecosim-cli` is asked to do: prints the help or the
 * version, runs a system headless, or serves the GUI as its engine process (Serve()).
 *
 * A run reports every message to the console (ConsoleSink) and to the log file, removes the
 * temporary folders that crashed runs left behind, reads the SSD, and loads and runs the system on an engine thread of
 * its own, which makes every FMU call. Nothing needs a display.
 *
 * @param arguments The arguments without the program name, UTF-8.
 * @param environment Streams, stop flag and environment; the pointers must not be null.
 * @return The exit code: kExitSuccess, kExitRunFailed, kExitConfigurationError or kExitInterrupted.
 */
int RunCommandLine(const std::vector<std::string>& arguments, const CliEnvironment& environment);

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_CLI_APP_H_
