// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_ENGINE_SERVER_H_
#define VECOSIM_CLI_ENGINE_SERVER_H_

#include <chrono>
#include <string>
#include <vector>

#include "cli/cli_app.h"
#include "cli/command_line.h"

namespace vecosim::cli {

/// How often the engine looks for commands and sends waiting messages.
inline constexpr std::chrono::milliseconds kServePollInterval {20};

/// How often the engine checks that the GUI process still runs.
inline constexpr std::chrono::milliseconds kParentWatchInterval {1000};

/// How long the engine waits for the run to stop after the GUI ended, before it ends at once (an FMU hangs in a call).
inline constexpr std::chrono::milliseconds kOrphanStopTimeout {5000};

/// How long the engine tries to send its last control messages (Finished) before it exits.
inline constexpr std::chrono::milliseconds kFinalSendTimeout {2000};

/**
 * @brief `vecosim-cli serve`: runs a system as the engine process of the GUI.
 *
 * The main thread owns the control socket (ZeroMQ DEALER, connected to the GUI's `--control`). It sends Hello with the
 * session token from the environment (link::kSessionTokenVariable) and then waits for Load; nothing is read or loaded
 * before. Load starts the engine thread, which reads the SSD, loads and checks the system, sends Loaded (with the
 * visualizer's streams) and StateChanged(Ready), and runs the system paused at the start under a cosim::RunControl,
 * whose status it turns into StateChanged and Progress messages (at most 10 per second). The main thread hands the GUI's
 * commands (Run, Pause, Step, Stop, SetPacing) to the run control: a Step to visualizer input k runs until the visualizer
 * received a message there. Every report goes to the log file and, as EngineReport, to the GUI. The visualizer
 * forwards its streams on the data channel (`--data`).
 *
 * When the run has ended and every node is shut down, Finished is sent as the last control message, and the process
 * exits once it has been delivered (at most kFinalSendTimeout). Exit codes as for `run`: 0, 1, 2 (also when loading fails),
 * 130 (stopped).
 *
 * The engine stops the run when the GUI process (`--parent-pid`) ends (checked every kParentWatchInterval; on Linux
 * also at once through SetParentDeathSignal()), and ends at once if the run has not stopped kOrphanStopTimeout later.
 *
 * @param command_line The options of `serve`.
 * @param arguments The arguments, for the log header.
 * @param environment Streams, stop flag, environment and hooks.
 * @return The exit code.
 */
int Serve(CommandLine command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment);

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_ENGINE_SERVER_H_
