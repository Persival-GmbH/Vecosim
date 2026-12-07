// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_INTERRUPT_H_
#define VECOSIM_CLI_INTERRUPT_H_

#include <atomic>

namespace vecosim::cli {

/// Exit code of a run that the user interrupted, as a POSIX shell reports a process ended by SIGINT.
inline constexpr int kExitInterrupted = 130;

/**
 * @brief Installs the handler for Ctrl+C: SIGINT and SIGTERM, and on Windows the console control events Ctrl+C
 * and Ctrl+Break. A signal inherited as ignored stays ignored.
 *
 * The first interruption prints a short note to stderr and sets the returned flag, so the run stops cleanly between two FMU calls and closes its traces.
 * A second one ends the process at once with kExitInterrupted, for an FMU that hangs inside a call; the
 * traces then stay readable up to their last flushed message.
 *
 * Call it once, on the main thread.
 *
 * @return The stop flag, set by the handler; valid for the lifetime of the process.
 */
const std::atomic<bool>& InstallInterruptHandler();

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_INTERRUPT_H_
