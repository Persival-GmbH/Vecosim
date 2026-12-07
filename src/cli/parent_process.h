// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_PARENT_PROCESS_H_
#define VECOSIM_CLI_PARENT_PROCESS_H_

#include <cstdint>

namespace vecosim::cli {

/**
 * @brief Lets the engine end with the GUI that started it. On Linux, asks the kernel to send SIGTERM
 * when the parent process ends (`prctl(PR_SET_PDEATHSIG)`), which the interrupt handler turns into a clean stop; on
 * other platforms nothing is set (Windows: the GUI's Job Object ends the engine). The parent watch of `serve` covers the
 * rest on all platforms.
 * @param parent_pid The GUI's process ID.
 * @return False if the parent is not that process any more (it ended before the signal was set); true otherwise.
 */
bool SetParentDeathSignal(std::uint64_t parent_pid);

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_PARENT_PROCESS_H_
