// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/cli_app.h"

#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "cli/command_line.h"
#include "cli/console_sink.h"
#include "cli/engine_server.h"
#include "cli/interrupt.h"
#include "cli/run_common.h"
#include "cosim/cosim_error.h"
#include "cosim/system_model.h"
#include "engine/system_runner.h"
#include "report/reporter.h"
#include "ssp/ssd_system.h"
#include "version.h"

namespace vecosim::cli {

namespace {

std::string PacingName(const cosim::PacingMode pacing) { return pacing == cosim::PacingMode::kUnlimited ? "unlimited" : "realtime"; }

std::string ExecutionName(const cosim::ExecutionMode execution) { return execution == cosim::ExecutionMode::kParallel ? "parallel" : "sequential"; }

/// A headless run: owns the reporter and runs the system.
class HeadlessRun {
   public:
    HeadlessRun(CommandLine command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment)
        : command_line_(std::move(command_line)), environment_(&environment) {
        reporter_.AddSink(std::make_shared<ConsoleSink>(*environment.out, *environment.err, MinimumSeverity(command_line_.verbosity)));
        OpenRunLog(reporter_, command_line_, arguments, environment);
    }

    int Execute() {
        RemoveStaleRunDirectories(reporter_, *environment_);
        int exit_code = kExitRunFailed;
        // The engine thread makes every FMU call, from loading to freeing; this thread only waits. The Ctrl+C
        // handler may run on either thread; it only sets the stop flag.
        std::thread engine([this, &exit_code] { exit_code = LoadAndRun(); });
        engine.join();
        reporter_.FlushRepeats();
        return exit_code;
    }

   private:
    // Runs on the engine thread; reports every problem and never throws.
    int LoadAndRun() noexcept {
        try {
            std::optional<cosim::SystemModel> system;
            try {
                system = ssp::ReadSsd(command_line_.system, reporter_);
            } catch (const cosim::ReportedError& error) {
                reporter_.Submit(error.Report());
                return kExitConfigurationError;
            }
            const std::string name = system->name;
            if (environment_->stop_requested->load()) {
                return ReportRunEnd(reporter_, name, cosim::RunResult::kInterrupted);  // before the FMUs are unpacked and loaded
            }
            engine::SystemRunner runner(std::move(*system), EngineOptionsOf(command_line_, *environment_, true), reporter_);
            try {
                runner.Load();
            } catch (const cosim::ConfigurationError&) {
                return kExitConfigurationError;  // reported by Load()
            }
            const cosim::RunSettings& settings = runner.Settings();
            reporter_.Submit({report::Severity::kInfo, name,
                              "The run starts at t = " + cosim::FormatSeconds(settings.start_time) +
                                  " and ends at t = " + cosim::FormatSeconds(settings.stop_time.value_or(cosim::Rational(0))) + " (pacing " + PacingName(settings.pacing) +
                                  ", execution " + ExecutionName(settings.execution) + ").",
                              ""});
            return ReportRunEnd(reporter_, name, runner.Run(*environment_->stop_requested));
        } catch (const cosim::ReportedError& error) {
            SubmitNoThrow(reporter_, error.Report());
        } catch (const std::exception& error) {
            SubmitNoThrow(reporter_,
                          {report::Severity::kError, command_line_.system.u8string(), std::string("The run failed: ") + error.what(), "See the log file for the messages before."});
        } catch (...) {
            SubmitNoThrow(reporter_,
                          {report::Severity::kError, command_line_.system.u8string(), "The run failed for an unknown reason.", "See the log file for the messages before."});
        }
        return kExitRunFailed;
    }

    CommandLine command_line_;
    const CliEnvironment* environment_;
    report::Reporter reporter_;
};

}  // namespace

int ExitCodeOf(const cosim::RunResult result) {
    switch (result) {
        case cosim::RunResult::kCompleted:
        case cosim::RunResult::kStoppedByComponent:
            return kExitSuccess;
        case cosim::RunResult::kInterrupted:
            return kExitInterrupted;
        case cosim::RunResult::kFailed:
            return kExitRunFailed;
    }
    return kExitRunFailed;
}

int RunCommandLine(const std::vector<std::string>& arguments, const CliEnvironment& environment) {
    if (environment.out == nullptr || environment.err == nullptr || environment.stop_requested == nullptr) {
        throw std::invalid_argument("RunCommandLine() needs the console streams and the stop flag.");
    }
    ParseResult parsed = ParseCommandLine(arguments);
    if (!parsed.command_line) {
        ConsoleSink(*environment.out, *environment.err, report::Severity::kInfo).OnReport(parsed.error, 1);
        return kExitConfigurationError;
    }
    switch (parsed.command_line->command) {
        case Command::kHelp:
            *environment.out << HelpText() << std::flush;
            return kExitSuccess;
        case Command::kVersion:
            *environment.out << "vecosim-cli " << kVersion << '\n' << std::flush;
            return kExitSuccess;
        case Command::kRun:
            break;
        case Command::kServe:
            return Serve(std::move(*parsed.command_line), arguments, environment);
    }
    return HeadlessRun(std::move(*parsed.command_line), arguments, environment).Execute();
}

}  // namespace vecosim::cli
