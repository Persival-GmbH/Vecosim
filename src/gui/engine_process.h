// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_ENGINE_PROCESS_H_
#define VECOSIM_GUI_ENGINE_PROCESS_H_

#include <chrono>
#include <filesystem>
#include <memory>

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include "report/reporter.h"

namespace vecosim::gui {

/**
 * @brief The engine process `vecosim-cli serve` of one run.
 *
 * - Keeps the last 64 KiB of the engine's stderr, where its crash handler writes the crash line; stdout is
 *   discarded, so a talkative FMU never blocks the engine on a full pipe.
 * - Windows: the engine runs in a Job Object with kill-on-close, so it ends when the GUI process ends for any reason,
 *   and is started without a console window. Linux: the engine asks for a signal when its parent thread ends
 *   (`--parent-pid`, `PR_SET_PDEATHSIG`), so Start() must be called from the GUI's main thread.
 * - Destroying the object kills a running engine.
 */
class EngineProcess : public QObject {
    Q_OBJECT

   public:
    /// How much of the engine's stderr is kept.
    static constexpr qsizetype kMaximumStderrSize = qsizetype {64} * 1024;

    /**
     * @brief Creates the object without a process.
     * @param reporter Receives problems of the Job Object (Windows).
     * @param parent Optional Qt parent.
     */
    explicit EngineProcess(std::shared_ptr<report::Reporter> reporter, QObject* parent = nullptr);
    ~EngineProcess() override;
    EngineProcess(const EngineProcess&) = delete;
    EngineProcess(EngineProcess&&) = delete;
    EngineProcess& operator=(const EngineProcess&) = delete;
    EngineProcess& operator=(EngineProcess&&) = delete;

    /**
     * @brief Starts the engine; emits Started() or FailedToStart(). Call from the main thread.
     * @param engine The engine executable.
     * @param arguments Its arguments.
     * @param environment Its environment (with the session token).
     */
    void Start(const std::filesystem::path& engine, const QStringList& arguments, const QProcessEnvironment& environment);

    /// @brief Kills the engine at once (TerminateProcess / SIGKILL); Ended() follows.
    void Kill();

    /**
     * @brief Waits until the engine has ended, blocking the calling thread. Ended() is emitted before it returns true.
     * @param timeout Maximum waiting time.
     * @return True if the engine is not running anymore.
     */
    bool WaitForEnd(std::chrono::milliseconds timeout);

    /// @return Whether the engine is starting or running.
    [[nodiscard]] bool IsRunning() const;

    /// @return The engine's process ID; 0 if it does not run.
    [[nodiscard]] qint64 ProcessId() const;

    /// @return The end of what the engine wrote to stderr (at most kMaximumStderrSize bytes).
    [[nodiscard]] QString CapturedStderr() const;

    /**
     * @brief Whether an end is a crash rather than an exit: a signal on Linux, an exception code (NTSTATUS error,
     * e.g. 0xC0000005) on Windows, where a crash ends the process "normally" with that code.
     * @param status How QProcess saw the end.
     * @param exit_code The exit code.
     * @return True for a crash.
     */
    static bool IsCrash(QProcess::ExitStatus status, int exit_code);

   signals:
    /// Emitted when the engine process runs.
    void Started();

    /**
     * @brief Emitted when the engine process ended, also after Kill().
     * @param exit_code Its exit code.
     * @param crashed Whether it crashed (IsCrash()).
     */
    void Ended(int exit_code, bool crashed);

    /**
     * @brief Emitted when the engine could not be started.
     * @param reason Why, e.g. "No such file or directory".
     */
    void FailedToStart(const QString& reason);

   private:
    void ReadStderr();
    void OnStarted();

    std::shared_ptr<report::Reporter> reporter_;
    QProcess process_;
    QByteArray stderr_;
    bool ended_ = false;  ///< Ended() or FailedToStart() was emitted for the current process.
#ifdef _WIN32
    void* job_ = nullptr;  ///< The Job Object handle (HANDLE), kept open for the lifetime of this object.
#endif
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_ENGINE_PROCESS_H_
