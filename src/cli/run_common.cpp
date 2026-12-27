// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/run_common.h"

#include <chrono>
#include <system_error>

#ifndef _WIN32
#include <sys/utsname.h>
#endif

#include "engine/crash_handler.h"
#include "engine/run_directory.h"
#include "report/session_log.h"
#include "version.h"

namespace vecosim::cli {

namespace {

constexpr const char* kSource = "vecosim-cli";

std::string OperatingSystemName() {
#ifdef _WIN32
    return "Windows";
#else
    utsname name {};
    if (uname(&name) != 0) {
        return "unknown";
    }
    return std::string(name.sysname) + " " + name.release + " " + name.machine;
#endif
}

std::string Joined(const std::vector<std::string>& arguments) {
    std::string text = "vecosim-cli";
    for (const std::string& argument : arguments) {
        text += " " + argument;
    }
    return text;
}

}  // namespace

report::Severity MinimumSeverity(const Verbosity verbosity) { return verbosity == Verbosity::kQuiet ? report::Severity::kError : report::Severity::kInfo; }

std::filesystem::path OpenRunLog(report::Reporter& reporter, const CommandLine& command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment) {
    const std::vector<std::string> header {
        std::string("Vecosim version: ") + kVersion,
        "Operating system: " + OperatingSystemName(),
        "Command line: " + Joined(arguments),
        "System: " + command_line.system.u8string(),
    };
    const report::SessionLog log =
        report::AddSessionLog(reporter, command_line.log_file.value_or(std::filesystem::path()), header, environment.lookup, std::chrono::system_clock::now());
    if (environment.install_crash_handler) {
        engine::InstallCrashHandler(log.path);
    }
    if (log.path.empty()) {
        reporter.Submit({report::Severity::kWarning, kSource, "No log file is written: " + log.problem, "Give a log file you may write with --log-file."});
    } else {
        reporter.Submit({report::Severity::kInfo, kSource, "Log file: " + log.path.u8string(), ""});
    }
    return log.path;
}

std::filesystem::path TemporaryDirectory(const CliEnvironment& environment) {
    if (!environment.temporary_directory.empty()) {
        return environment.temporary_directory;
    }
    std::error_code error;
    return std::filesystem::temp_directory_path(error);
}

void RemoveStaleRunDirectories(report::Reporter& reporter, const CliEnvironment& environment) {
    const std::filesystem::path parent = TemporaryDirectory(environment);
    if (parent.empty()) {
        return;  // reported by the engine when it creates its own folder
    }
    const engine::StaleRunDirectories stale = engine::RemoveStaleRunDirectories(parent, engine::IsProcessRunning, std::filesystem::file_time_type::clock::now());
    if (!stale.removed.empty()) {
        reporter.Submit({report::Severity::kInfo, parent.u8string(),
                         "Removed " + std::to_string(stale.removed.size()) + " temporary " + (stale.removed.size() == 1 ? "folder" : "folders") +
                             " left behind by earlier runs that did not end normally.",
                         ""});
    }
    for (const std::filesystem::path& folder : stale.remaining) {
        reporter.Submit({report::Severity::kWarning, folder.u8string(), "The temporary folder of an earlier run that did not end normally cannot be removed completely.",
                         "Remove it yourself."});
    }
}

engine::EngineOptions EngineOptionsOf(const CommandLine& command_line, const CliEnvironment& environment, const bool headless) {
    engine::EngineOptions options;
    options.output_directory = command_line.output_dir;
    options.headless = headless;
    options.overrides.stop_time = command_line.end_time;
    options.overrides.pacing = command_line.pacing;
    options.overrides.execution = command_line.execution;
    options.temporary_directory = environment.temporary_directory;
    options.fmu_debug_logging = command_line.verbosity == Verbosity::kVerbose;
    return options;
}

int ReportRunEnd(report::Reporter& reporter, const std::string& name, const cosim::RunResult result) {
    switch (result) {
        case cosim::RunResult::kCompleted:
        case cosim::RunResult::kStoppedByComponent:
            reporter.Submit({report::Severity::kInfo, name, "The run completed.", ""});
            break;
        case cosim::RunResult::kInterrupted:
            reporter.Submit({report::Severity::kInfo, name, "The run was interrupted; the traces written so far are complete and closed.", ""});
            break;
        case cosim::RunResult::kFailed:
            reporter.Submit({report::Severity::kError, name, "The run failed.", "Fix the errors reported above; the traces hold the messages up to the failure."});
            break;
    }
    return ExitCodeOf(result);
}

void SubmitNoThrow(report::Reporter& reporter, const report::Report& report) noexcept {
    try {
        reporter.Submit(report);
    } catch (...) {
        // Out of memory while reporting: the exit code still says what happened.
        static_cast<void>(0);
    }
}

}  // namespace vecosim::cli
