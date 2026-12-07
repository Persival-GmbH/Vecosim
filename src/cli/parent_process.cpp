// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/parent_process.h"

#ifdef __linux__
#include <csignal>

#include <sys/prctl.h>
#include <unistd.h>
#endif

namespace vecosim::cli {

bool SetParentDeathSignal([[maybe_unused]] const std::uint64_t parent_pid) {
#ifdef __linux__
    // The signal comes when the thread that started this process ends; the GUI starts the engine from its main thread.
    if (prctl(PR_SET_PDEATHSIG, SIGTERM) != 0) {
        return true;  // not set; the parent watch still stops the run
    }
    // The parent may have ended before the call; then this process belongs to another one already.
    return static_cast<std::uint64_t>(getppid()) == parent_pid;
#else
    return true;
#endif
}

}  // namespace vecosim::cli
