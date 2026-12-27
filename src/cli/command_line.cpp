// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/command_line.h"

#include <algorithm>
#include <charconv>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vecosim::cli {

namespace {

constexpr std::string_view kSeeHelp = " See vecosim-cli --help.";

/// A usage error, thrown inside the parser only and turned into the ParseResult.
class UsageError : public std::runtime_error {
   public:
    UsageError(const std::string& message, std::string hint) : std::runtime_error(message), hint_(std::move(hint)) {}

    [[nodiscard]] const std::string& Hint() const { return hint_; }

   private:
    std::string hint_;
};

std::string Quoted(const std::string_view text) { return "\"" + std::string(text) + "\""; }

bool IsHelp(const std::string& argument) { return argument == "--help" || argument == "-h"; }

// The arguments before "--", where options are recognized.
std::vector<std::string> OptionArea(const std::vector<std::string>& arguments) {
    const auto end = std::find(arguments.begin(), arguments.end(), "--");
    return {arguments.begin(), end};
}

// The engine connects only to the GUI on the same computer: tcp://127.0.0.1:<port>.
bool IsLoopbackEndpoint(const std::string& endpoint) {
    constexpr std::string_view kPrefix = "tcp://127.0.0.1:";
    if (endpoint.size() <= kPrefix.size() || endpoint.compare(0, kPrefix.size(), kPrefix) != 0) {
        return false;
    }
    const std::string_view port = std::string_view(endpoint).substr(kPrefix.size());
    unsigned int value = 0;
    const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
    constexpr unsigned int kMaximumPort = 65535;
    return error == std::errc() && end == port.data() + port.size() && value >= 1 && value <= kMaximumPort;
}

class RunParser {
   public:
    RunParser(const std::vector<std::string>& arguments, const Command command) : arguments_(&arguments), command_(command) {}

    CommandLine Parse() {
        CommandLine result;
        result.command = command_;
        bool options_ended = false;
        std::vector<std::string> positional;
        for (position_ = 1; position_ < arguments_->size(); ++position_) {
            const std::string& argument = (*arguments_)[position_];
            if (!options_ended && argument == "--") {
                options_ended = true;
            } else if (!options_ended && argument.size() > 1 && argument[0] == '-') {
                ParseOption(argument, result);
            } else {
                positional.push_back(argument);
            }
        }
        if (positional.empty()) {
            throw UsageError("The system to run is missing.", "Give the SSD file of the system: vecosim-cli run <system.ssd>.");
        }
        if (positional.size() > 1) {
            throw UsageError("Only one system can be run, but " + Quoted(positional[1]) + " follows " + Quoted(positional[0]) + ".",
                             "Give a single SSD file; put a path that contains spaces in quotes.");
        }
        if (positional.front().empty()) {
            throw UsageError("The path of the system is empty.", "Give the SSD file of the system: vecosim-cli run <system.ssd>.");
        }
        result.system = std::filesystem::u8path(positional.front());
        if (command_ == Command::kServe && (result.control_endpoint.empty() || result.data_endpoint.empty() || !result.parent_pid)) {
            throw UsageError("The command serve needs the options --control, --data and --parent-pid.",
                             "The command serve is used by the Vecosim GUI; to run a system yourself, use vecosim-cli run.");
        }
        return result;
    }

   private:
    void ParseOption(const std::string& argument, CommandLine& result) {
        const std::size_t equals = argument.find('=');
        const std::string name = argument.substr(0, equals);
        std::optional<std::string> inline_value;
        if (equals != std::string::npos) {
            inline_value = argument.substr(equals + 1);
        }
        if (!seen_.insert(name).second) {
            throw UsageError("The option " + name + " is given more than once.", "Give each option once.");
        }
        if (name == "--quiet" || name == "--verbose") {
            if (inline_value) {
                throw UsageError("The option " + name + " takes no value.", "Write " + name + " without " + Quoted("=" + *inline_value) + ".");
            }
            ParseFlag(name, result);
            return;
        }
        if (name == "--end-time") {
            result.end_time = ParseEndTime(Value(name, inline_value));
        } else if (name == "--pacing") {
            result.pacing = ParsePacing(Value(name, inline_value));
        } else if (name == "--execution") {
            result.execution = ParseExecution(Value(name, inline_value));
        } else if (name == "--output-dir") {
            result.output_dir = std::filesystem::u8path(Value(name, inline_value));
        } else if (name == "--log-file") {
            result.log_file = std::filesystem::u8path(Value(name, inline_value));
        } else if (command_ == Command::kServe && (name == "--control" || name == "--data")) {
            std::string endpoint = Value(name, inline_value);
            if (!IsLoopbackEndpoint(endpoint)) {
                throw UsageError("The endpoint " + Quoted(endpoint) + " of " + name + " is not a local TCP endpoint.", "Write e.g. " + name + " tcp://127.0.0.1:41234.");
            }
            (name == "--control" ? result.control_endpoint : result.data_endpoint) = std::move(endpoint);
        } else if (command_ == Command::kServe && name == "--parent-pid") {
            result.parent_pid = ParseProcessId(Value(name, inline_value));
        } else {
            throw UsageError("The option " + Quoted(name) + " is unknown.",
                             "Use one of --end-time, --pacing, --execution, --output-dir, --log-file, --quiet and --verbose." + std::string(kSeeHelp));
        }
    }

    static void ParseFlag(const std::string& name, CommandLine& result) {
        const Verbosity verbosity = name == "--quiet" ? Verbosity::kQuiet : Verbosity::kVerbose;
        if (result.verbosity != Verbosity::kNormal && result.verbosity != verbosity) {
            throw UsageError("The options --quiet and --verbose exclude each other.", "Give at most one of them.");
        }
        result.verbosity = verbosity;
    }

    // The value of an option: after "=", else the next argument.
    std::string Value(const std::string& name, const std::optional<std::string>& inline_value) {
        std::string value;
        if (inline_value) {
            value = *inline_value;
        } else if (position_ + 1 < arguments_->size() && (*arguments_)[position_ + 1] != "--") {
            value = (*arguments_)[++position_];
        } else {
            throw UsageError("The option " + name + " needs a value.", "Write e.g. " + name + " " + Example(name) + ".");
        }
        if (value.empty()) {
            throw UsageError("The value of " + name + " is empty.", "Write e.g. " + name + " " + Example(name) + ".");
        }
        return value;
    }

    static std::string Example(const std::string& name) {
        if (name == "--end-time") {
            return "10";
        }
        if (name == "--pacing") {
            return "realtime";
        }
        if (name == "--execution") {
            return "parallel";
        }
        if (name == "--control" || name == "--data") {
            return "tcp://127.0.0.1:41234";
        }
        if (name == "--parent-pid") {
            return "4242";
        }
        return name == "--log-file" ? "run.log" : "output";
    }

    static std::uint64_t ParseProcessId(const std::string& text) {
        std::uint64_t value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc() || end != text.data() + text.size() || value == 0) {
            throw UsageError("The process ID " + Quoted(text) + " is not a positive whole number.", "Write e.g. --parent-pid 4242.");
        }
        return value;
    }

    static cosim::Rational ParseEndTime(const std::string& text) {
        const std::optional<cosim::Rational> time = cosim::Rational::Parse(text);
        if (!time || *time <= cosim::Rational(0)) {
            throw UsageError("The end time " + Quoted(text) + " is not a positive number of seconds.", "Write e.g. --end-time 10, --end-time 2.5 or --end-time 1/3.");
        }
        return *time;
    }

    static cosim::PacingMode ParsePacing(const std::string& text) {
        if (text == "realtime") {
            return cosim::PacingMode::kRealTimeLimited;
        }
        if (text == "unlimited") {
            return cosim::PacingMode::kUnlimited;
        }
        throw UsageError("The pacing " + Quoted(text) + " is unknown.", "Use --pacing realtime (never faster than real time) or --pacing unlimited (as fast as possible).");
    }

    static cosim::ExecutionMode ParseExecution(const std::string& text) {
        if (text == "sequential") {
            return cosim::ExecutionMode::kSequential;
        }
        if (text == "parallel") {
            return cosim::ExecutionMode::kParallel;
        }
        throw UsageError("The execution mode " + Quoted(text) + " is unknown.",
                         "Use --execution sequential (one FMU after another) or --execution parallel (independent FMUs at the same time).");
    }

    const std::vector<std::string>* arguments_;
    Command command_;
    std::size_t position_ = 0;
    std::set<std::string> seen_;
};

CommandLine ParseOrThrow(const std::vector<std::string>& arguments) {
    const std::vector<std::string> options = OptionArea(arguments);
    if (std::any_of(options.begin(), options.end(), IsHelp)) {
        return CommandLine {};
    }
    if (std::find(options.begin(), options.end(), "--version") != options.end()) {
        if (arguments.size() != 1) {
            throw UsageError("The option --version takes no other arguments.", "Run vecosim-cli --version on its own.");
        }
        CommandLine result;
        result.command = Command::kVersion;
        return result;
    }
    if (arguments.empty()) {
        throw UsageError("No command was given.", "Run a system with vecosim-cli run <system.ssd>." + std::string(kSeeHelp));
    }
    if (arguments.front() == "serve") {
        return RunParser(arguments, Command::kServe).Parse();
    }
    if (arguments.front() != "run") {
        throw UsageError("The command " + Quoted(arguments.front()) + " is unknown.", "Run a system with vecosim-cli run <system.ssd>." + std::string(kSeeHelp));
    }
    return RunParser(arguments, Command::kRun).Parse();
}

}  // namespace

ParseResult ParseCommandLine(const std::vector<std::string>& arguments) {
    try {
        return {ParseOrThrow(arguments), {}};
    } catch (const UsageError& error) {
        return {std::nullopt, report::Report {report::Severity::kError, kCommandLineSource, error.what(), error.Hint()}};
    }
}

std::string HelpText() {
    return "Usage: vecosim-cli run <system.ssd> [options]\n"
           "       vecosim-cli serve <system.ssd> --control <endpoint> --data <endpoint> --parent-pid <pid> [options]\n"
           "       vecosim-cli --version\n"
           "       vecosim-cli --help\n"
           "\n"
           "Runs a co-simulation system (an SSP system structure description, .ssd) without a GUI and without a display.\n"
           "\n"
           "Options of run:\n"
           "  --end-time <seconds>   End time of the simulation, e.g. 10, 2.5 or 1/3; overrides the stop time of the\n"
           "                         system. A run needs an end time from the system or from this option.\n"
           "  --pacing <mode>        unlimited: as fast as possible (default); realtime: never faster than real time.\n"
           "  --execution <mode>     sequential: step the FMUs one after another; parallel: step FMUs that do not depend\n"
           "                         on each other at the same time, each on a thread of its own. Overrides the system's\n"
           "                         execution mode (default: sequential).\n"
           "  --output-dir <folder>  Folder for the traces of all trace writers, instead of their own output folders.\n"
           "  --log-file <file>      Write the log to this file instead of the standard log folder.\n"
           "  --quiet                Print only errors; the log file still gets every message.\n"
           "  --verbose              Also switch on the debug logging of the FMUs.\n"
           "\n"
           "serve runs a system as the engine process of the Vecosim GUI, which starts it; it is not meant to be used by hand.\n"
           "It takes the options of run, but needs no end time.\n"
           "\n"
           "Infos and warnings are printed to stdout, errors to stderr. Ctrl+C (or SIGTERM) stops the run cleanly; the traces are\n"
           "closed. Press it twice to end at once.\n"
           "\n"
           "Exit codes:\n"
           "  0    The run completed.\n"
           "  1    The run failed.\n"
           "  2    Usage, configuration or loading error; nothing was run.\n"
           "  130  The run was interrupted.\n";
}

}  // namespace vecosim::cli
