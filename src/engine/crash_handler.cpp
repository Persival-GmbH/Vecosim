// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/crash_handler.h"

#include <array>
#include <atomic>
#include <csignal>
#include <cstring>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace vecosim::engine {

namespace {

// Read by the crash handler; written by CrashScope. A signal handler can only reach global state. One per thread,
// because FMUs may run on several threads at once (parallel execution mode): a fatal signal is handled on the thread
// that caused it, which so finds its own context. Constant-initialized, so reading it needs no allocation.
thread_local std::atomic<const char*> current_context {nullptr};  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): read by the signal handler
// The innermost context of every thread that is inside a CrashScope, for a crash on a thread without one, e.g. a thread
// an FMU started itself. Each such thread holds one slot from its outermost scope to the end of it.
constexpr std::size_t kActiveSlots = 64;
std::array<std::atomic<const char*>, kActiveSlots> active_contexts {};  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): read by the signal handler
// The slot of this thread in active_contexts; kActiveSlots: none (all were taken, or the thread is in no scope).
thread_local std::size_t active_slot = kActiveSlots;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): per thread
constexpr const char* kContextSeparator = " or ";
// File descriptor of the log file opened for appending; -1 if there is none.
std::atomic<int> log_descriptor {-1};  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): read by the signal handler

constexpr const char* kSeverity = "[Error] ";
constexpr const char* kWithContext = " crashed (";
constexpr const char* kWithoutContext = "Vecosim crashed (";
constexpr const char* kUnknownCause = "unknown cause";
constexpr const char* kContextHint =
    "). Hint: The process crashed inside this call. Check the component, its parameters and its messages above, and report the crash to its supplier with this log "
    "file.\n";
constexpr const char* kNoContextHint = "). Hint: Please report this crash to the Vecosim developers with this log file.\n";

// Appends text to the buffer as far as it fits, keeping room for the NUL.
void Append(char* buffer, const std::size_t capacity, std::size_t& length, const char* text) noexcept {
    for (const char* character = text; *character != '\0' && length + 1 < capacity; ++character) {
        buffer[length++] = *character;
    }
}

void WriteAll(const int descriptor, const char* data, std::size_t size) noexcept {
    while (size > 0) {
#ifdef _WIN32
        const int written = _write(descriptor, data, static_cast<unsigned int>(size));
#else
        const ssize_t written = write(descriptor, data, size);
#endif
        if (written <= 0) {
            return;
        }
        data += written;
        size -= static_cast<std::size_t>(written);
    }
}

// Writes the crash line to stderr and the log file. Async-signal-safe.
void ReportCrash(const char* cause) noexcept {
    std::array<char, kCrashLineCapacity> contexts {};
    const char* context = CrashContextOfThread(contexts.data(), contexts.size());
    std::array<char, kCrashLineCapacity> line {};
    const std::size_t length = FormatCrashLine(line.data(), line.size(), context, cause);
#ifdef _WIN32
    constexpr int kStandardError = 2;
#else
    constexpr int kStandardError = STDERR_FILENO;
#endif
    WriteAll(kStandardError, line.data(), length);
    const int descriptor = log_descriptor.load();
    if (descriptor >= 0) {
        WriteAll(descriptor, line.data(), length);
    }
}

const char* SignalCause(const int signal_number) noexcept {
    switch (signal_number) {
        case SIGSEGV:
            return "signal SIGSEGV, invalid memory access";
        case SIGFPE:
            return "signal SIGFPE, arithmetic error";
        case SIGILL:
            return "signal SIGILL, illegal instruction";
        case SIGABRT:
            return "signal SIGABRT, aborted";
#ifdef SIGBUS
        case SIGBUS:
            return "signal SIGBUS, bus error";
#endif
        default:
            return "fatal signal";
    }
}

#ifdef _WIN32
constexpr std::array kFatalSignals {SIGABRT};

void HandleFatalSignal(const int signal_number) {
    ReportCrash(SignalCause(signal_number));
    std::signal(signal_number, SIG_DFL);
    std::raise(signal_number);
}

LONG WINAPI HandleUnhandledException(EXCEPTION_POINTERS* exception) {
    const DWORD code = exception != nullptr && exception->ExceptionRecord != nullptr ? exception->ExceptionRecord->ExceptionCode : 0;
    ReportCrash(code == EXCEPTION_ACCESS_VIOLATION ? "access violation" : "unhandled exception");
    return EXCEPTION_CONTINUE_SEARCH;
}

int OpenForAppending(const std::filesystem::path& path) { return _wopen(path.c_str(), _O_WRONLY | _O_APPEND | _O_BINARY); }

void CloseDescriptor(const int descriptor) { _close(descriptor); }

void InstallHandlers() {
    SetUnhandledExceptionFilter(HandleUnhandledException);
    for (const int signal_number : kFatalSignals) {
        std::signal(signal_number, HandleFatalSignal);
    }
}
#else
constexpr std::array kFatalSignals {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};

void HandleFatalSignal(const int signal_number) {
    ReportCrash(SignalCause(signal_number));
    // SA_RESETHAND has restored the default action: the process now dies as it would have without this handler.
    std::raise(signal_number);
}

int OpenForAppending(const std::filesystem::path& path) { return open(path.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC); }

void CloseDescriptor(const int descriptor) { close(descriptor); }

void InstallHandlers() {
    struct sigaction action {};

    action.sa_handler = HandleFatalSignal;
    sigemptyset(&action.sa_mask);
    // Once only, and the signal is not blocked while handling it, so raising it again ends the process.
    action.sa_flags = SA_RESETHAND | SA_NODEFER;
    for (const int signal_number : kFatalSignals) {
        sigaction(signal_number, &action, nullptr);
    }
}
#endif

}  // namespace

CrashScope::CrashScope(std::string context) : context_(std::move(context)), previous_(current_context.exchange(context_.c_str())) {
    if (active_slot < kActiveSlots) {
        active_contexts.at(active_slot).store(context_.c_str());
        return;
    }
    for (std::size_t slot = 0; slot < kActiveSlots; ++slot) {
        const char* expected = nullptr;
        if (active_contexts.at(slot).compare_exchange_strong(expected, context_.c_str())) {
            active_slot = slot;
            return;
        }
    }
    // All slots are taken: a crash on a thread without a scope then cannot name this call.
}

CrashScope::~CrashScope() {
    current_context.store(previous_);
    if (active_slot < kActiveSlots) {
        active_contexts.at(active_slot).store(previous_);
        if (previous_ == nullptr) {
            active_slot = kActiveSlots;  // the outermost scope of this thread has ended
        }
    }
}

const char* CurrentCrashContext() noexcept { return current_context.load(); }

const char* CrashContextOfThread(char* buffer, const std::size_t capacity) noexcept {
    if (const char* own = current_context.load()) {
        return own;
    }
    if (buffer == nullptr || capacity == 0) {
        return nullptr;
    }
    std::size_t length = 0;
    bool any = false;
    for (const std::atomic<const char*>& slot : active_contexts) {
        const char* context = slot.load();
        if (context == nullptr) {
            continue;
        }
        if (any) {
            Append(buffer, capacity, length, kContextSeparator);
        }
        Append(buffer, capacity, length, context);
        any = true;
    }
    buffer[length] = '\0';
    return any ? buffer : nullptr;
}

std::size_t FormatCrashLine(char* buffer, const std::size_t capacity, const char* context, const char* cause) noexcept {
    if (buffer == nullptr || capacity == 0) {
        return 0;
    }
    std::size_t length = 0;
    Append(buffer, capacity, length, kSeverity);
    const bool has_context = context != nullptr && *context != '\0';
    if (has_context) {
        Append(buffer, capacity, length, context);
        Append(buffer, capacity, length, kWithContext);
    } else {
        Append(buffer, capacity, length, kWithoutContext);
    }
    Append(buffer, capacity, length, cause != nullptr ? cause : kUnknownCause);
    // The hint and the newline always fit: they are written over the end of a truncated context if needed.
    const char* hint = has_context ? kContextHint : kNoContextHint;
    const std::size_t hint_length = std::strlen(hint);
    if (length + hint_length + 1 > capacity) {
        length = capacity > hint_length + 1 ? capacity - hint_length - 1 : 0;
    }
    Append(buffer, capacity, length, hint);
    buffer[length] = '\0';
    return length;
}

bool InstallCrashHandler(const std::filesystem::path& log_file) {
    const int descriptor = log_file.empty() ? -1 : OpenForAppending(log_file);
    const int previous = log_descriptor.exchange(descriptor);
    if (previous >= 0) {
        CloseDescriptor(previous);
    }
    InstallHandlers();
    return log_file.empty() || descriptor >= 0;
}

}  // namespace vecosim::engine
