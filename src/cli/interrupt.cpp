// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/interrupt.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace vecosim::cli {

namespace {

// Written from the signal handler: lock-free, so the access is async-signal-safe.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): shared with the signal handler by necessity.
std::atomic<bool> stop_requested {false};
static_assert(std::atomic<bool>::is_always_lock_free, "the stop flag is set from a signal handler");

constexpr char kStopMessage[] = "Stopping the run cleanly; press Ctrl+C again to end at once.\n";

// Async-signal-safe: no allocation, no stream; the message tells the user that the first Ctrl+C was seen, which matters
// while FMUs are still being unpacked and loaded.
void WriteStopMessage() {
#ifdef _WIN32
    // The console control handler runs on a thread of its own, not in a signal context.
    std::fputs(kStopMessage, stderr);
#else
    const ssize_t written = write(STDERR_FILENO, kStopMessage, sizeof(kStopMessage) - 1);
    static_cast<void>(written);  // nothing to do if stderr is gone
#endif
}

void Interrupt() {
    if (stop_requested.exchange(true)) {
        std::_Exit(kExitInterrupted);
    }
    WriteStopMessage();
}

#ifdef _WIN32
BOOL WINAPI HandleConsoleControl(const DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        Interrupt();
        return TRUE;
    }
    return FALSE;  // closing the console, logging off, shutting down: the default handling ends the process
}
#else
extern "C" void HandleStopSignal(int /*signal*/) { Interrupt(); }

// SIGINT is Ctrl+C; SIGTERM is how CI job cancellation, timeout and docker stop end a process. Both stop cleanly. A signal
// that the process inherited as ignored (e.g. SIGINT of a background job of a non-interactive shell) stays ignored.
void InstallSignalHandler(const int signal) {
    struct sigaction previous {};

    if (sigaction(signal, nullptr, &previous) == 0 && previous.sa_handler == SIG_IGN) {  // NOLINT(cppcoreguidelines-pro-type-union-access): POSIX API
        return;
    }

    struct sigaction action {};

    action.sa_handler = HandleStopSignal;  // NOLINT(cppcoreguidelines-pro-type-union-access): POSIX API
    sigemptyset(&action.sa_mask);
    // Restart interrupted system calls (e.g. file writes of the trace writer) instead of failing them.
    action.sa_flags = SA_RESTART;
    sigaction(signal, &action, nullptr);
}
#endif

}  // namespace

const std::atomic<bool>& InstallInterruptHandler() {
#ifdef _WIN32
    SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
#else
    InstallSignalHandler(SIGINT);
    InstallSignalHandler(SIGTERM);
#endif
    return stop_requested;
}

}  // namespace vecosim::cli
