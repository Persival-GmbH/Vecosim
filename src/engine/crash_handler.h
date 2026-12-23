// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_CRASH_HANDLER_H_
#define VECOSIM_ENGINE_CRASH_HANDLER_H_

#include <cstddef>
#include <filesystem>
#include <string>

namespace vecosim::engine {

/**
 * @brief Names the call the engine is about to make into foreign code, e.g. "camera: fmi2DoStep at t = 0.3 s", for
 * the crash handler. Restores the previous context on destruction.
 *
 * Scopes nest per thread: every thread that calls into foreign code (the engine thread, and the worker threads of the
 * parallel execution mode) has its own context. The context is published through a thread-local atomic pointer to
 * the scope's own copy of the text, so the crash handler, which runs on the thread that crashed, can read it without
 * allocating. For a crash on a thread without a scope, e.g. one an FMU started itself, the handler names the contexts of
 * all threads that are inside a scope (CrashContextOfThread()).
 */
class CrashScope {
   public:
    /**
     * @brief Publishes a context.
     * @param context The text, without a trailing period.
     */
    explicit CrashScope(std::string context);

    /// Restores the context that was current before this scope.
    ~CrashScope();

    CrashScope(const CrashScope&) = delete;
    CrashScope(CrashScope&&) = delete;
    CrashScope& operator=(const CrashScope&) = delete;
    CrashScope& operator=(CrashScope&&) = delete;

   private:
    std::string context_;
    const char* previous_;
};

/// @return The context of the calling thread's innermost CrashScope, or null if there is none. Async-signal-safe.
const char* CurrentCrashContext() noexcept;

/**
 * @brief The context the crash handler names for a crash on the calling thread: the thread's own context, else the
 * contexts of all threads that are inside a CrashScope, joined with " or ". The second case is a crash on a thread
 * that Vecosim did not start, e.g. a thread of an FMU, while one or more FMU calls run. Async-signal-safe.
 * @param buffer Receives the joined contexts, NUL-terminated and truncated to fit; not used for the thread's own one.
 * @param capacity Size of the buffer.
 * @return The context, or null if no thread is inside a CrashScope.
 */
const char* CrashContextOfThread(char* buffer, std::size_t capacity) noexcept;

/// Size of the buffer FormatCrashLine() needs for any context: longer contexts are truncated.
inline constexpr std::size_t kCrashLineCapacity = 1024;

/**
 * @brief Formats the log line written when the process crashes, in the format of the log file (LogFileSink):
 * "[Error] <context> crashed (<cause>). Hint: ...", or "[Error] Vecosim crashed (<cause>). Hint: ..." without a
 * context. The line ends with a newline.
 *
 * Async-signal-safe: no allocation and no locale; only copies characters.
 *
 * @param buffer Receives the line, NUL-terminated; truncated to fit.
 * @param capacity Size of the buffer; at least 1.
 * @param context The context (CurrentCrashContext()); may be null.
 * @param cause What happened, e.g. "signal SIGSEGV"; may be null.
 * @return Number of characters written, without the NUL.
 */
std::size_t FormatCrashLine(char* buffer, std::size_t capacity, const char* context, const char* cause) noexcept;

/**
 * @brief Installs the handler for fatal errors of the process.
 *
 * On a fatal signal (SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT; on Windows an unhandled structured exception or SIGABRT),
 * the handler writes FormatCrashLine() with the current context to stderr and appends it to the log file, then lets the
 * process die as it would have without the handler (the default action of the signal). The log file sink flushes after
 * every report, so the log holds every message up to the crash, followed by this line. Trace files are flushed after
 * every message and stay readable.
 *
 * Call it once at start-up on the main thread, after the log file is created. Calling it again replaces the log file.
 *
 * @param log_file The log file to append to; empty: stderr only.
 * @return False if the log file cannot be opened for appending (the handler is installed all the same, for stderr).
 */
bool InstallCrashHandler(const std::filesystem::path& log_file);

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_CRASH_HANDLER_H_
