// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/engine_process.h"

#include <string>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vecosim::gui {

namespace {

// How long the destructor waits for a killed engine to be reaped.
constexpr int kReapTimeoutMs = 2000;

#ifdef _WIN32
// Exception codes (NTSTATUS errors, e.g. 0xC0000005 for an access violation) have both top bits set.
constexpr unsigned int kNtStatusErrorMask = 0xC0000000U;
#endif

}  // namespace

EngineProcess::EngineProcess(std::shared_ptr<report::Reporter> reporter, QObject* parent) : QObject(parent), reporter_(std::move(reporter)) {
    // The engine's stdout is not needed (its reports reach the GUI over the control channel); a full pipe would block it.
    process_.setStandardOutputFile(QProcess::nullDevice());
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&process_, &QProcess::readyReadStandardError, this, &EngineProcess::ReadStderr);
    connect(&process_, &QProcess::started, this, &EngineProcess::OnStarted);
    connect(&process_, &QProcess::finished, this, [this](const int exit_code, const QProcess::ExitStatus status) {
        ReadStderr();
        if (!ended_) {
            ended_ = true;
            emit Ended(exit_code, IsCrash(status, exit_code));
        }
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](const QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !ended_) {
            ended_ = true;
            emit FailedToStart(process_.errorString());
        }
    });
#ifdef _WIN32
    // Kill-on-close: when the GUI process ends for any reason, its last handle to the job closes and Windows ends the
    // engine. Nested jobs (Windows 8 and later) make this work inside an IDE's or a CI runner's job, too.
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job_ == nullptr || SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) == 0) {
        // A job without kill-on-close is of no use; the engine then runs without one.
        if (job_ != nullptr) {
            CloseHandle(job_);
            job_ = nullptr;
        }
        reporter_->Submit({report::Severity::kWarning, "engine", "The engine cannot be tied to the lifetime of Vecosim (Job Object error " + std::to_string(GetLastError()) + ").",
                           "If Vecosim is ended from the Task Manager, end vecosim-cli.exe there as well."});
    }
    // No console window for the console program vecosim-cli.exe, also when the GUI was started from a console.
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) { arguments->flags |= CREATE_NO_WINDOW; });
#endif
}

EngineProcess::~EngineProcess() {
    // No signals from the dying process reach a half-destroyed owner.
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(kReapTimeoutMs);
    }
#ifdef _WIN32
    if (job_ != nullptr) {
        CloseHandle(job_);
    }
#endif
}

void EngineProcess::Start(const std::filesystem::path& engine, const QStringList& arguments, const QProcessEnvironment& environment) {
    stderr_.clear();
    ended_ = false;
    process_.setProcessEnvironment(environment);
    process_.start(QString::fromStdString(engine.u8string()), arguments);
}

void EngineProcess::Kill() {
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
    }
}

bool EngineProcess::WaitForEnd(const std::chrono::milliseconds timeout) {
    if (process_.state() == QProcess::NotRunning) {
        return true;
    }
    return process_.waitForFinished(static_cast<int>(timeout.count()));
}

bool EngineProcess::IsRunning() const { return process_.state() != QProcess::NotRunning; }

qint64 EngineProcess::ProcessId() const { return process_.processId(); }

QString EngineProcess::CapturedStderr() const { return QString::fromUtf8(stderr_); }

bool EngineProcess::IsCrash(const QProcess::ExitStatus status, const int exit_code) {
    if (status == QProcess::CrashExit) {
        return true;
    }
#ifdef _WIN32
    return (static_cast<unsigned int>(exit_code) & kNtStatusErrorMask) == kNtStatusErrorMask;
#else
    static_cast<void>(exit_code);
    return false;
#endif
}

void EngineProcess::ReadStderr() {
    stderr_.append(process_.readAllStandardError());
    if (stderr_.size() > kMaximumStderrSize) {
        stderr_.remove(0, stderr_.size() - kMaximumStderrSize);
    }
}

void EngineProcess::OnStarted() {
#ifdef _WIN32
    if (job_ != nullptr) {
        // The engine reads nothing before the GUI's Load, so assigning it right after the start is race-free.
        HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(process_.processId()));
        if (process == nullptr || AssignProcessToJobObject(job_, process) == 0) {
            reporter_->Submit({report::Severity::kWarning, "engine",
                               "The engine cannot be tied to the lifetime of Vecosim (Job Object error " + std::to_string(GetLastError()) + ").",
                               "If Vecosim is ended from the Task Manager, end vecosim-cli.exe there as well."});
        }
        if (process != nullptr) {
            CloseHandle(process);
        }
    }
#endif
    emit Started();
}

}  // namespace vecosim::gui
