// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/crash_report.h"

#include <cstddef>
#include <sstream>

namespace vecosim::link {

namespace {

constexpr std::string_view kErrorPrefix = "[Error] ";
constexpr std::string_view kCrashed = " crashed (";
constexpr std::string_view kHintSeparator = ". Hint: ";

std::string_view TrimLineEnd(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    return line;
}

std::optional<CrashLine> ParseCrashLine(std::string_view line) {
    line = TrimLineEnd(line);
    if (line.substr(0, kErrorPrefix.size()) != kErrorPrefix || line.find(kCrashed) == std::string_view::npos) {
        return std::nullopt;
    }
    line.remove_prefix(kErrorPrefix.size());
    const std::size_t hint = line.find(kHintSeparator);
    if (hint == std::string_view::npos) {
        return CrashLine {std::string(line), {}};
    }
    return CrashLine {std::string(line.substr(0, hint + 1)), std::string(line.substr(hint + kHintSeparator.size()))};
}

std::string ExitDescription(const EngineExit& exit) {
    std::ostringstream text;
    if (exit.crashed) {
#ifdef _WIN32
        text << "The engine stopped unexpectedly with the exception code 0x" << std::hex << std::uppercase << static_cast<unsigned int>(exit.exit_code) << ".";
#else
        text << "The engine stopped unexpectedly (it was ended by a signal).";
#endif
    } else {
        text << "The engine stopped unexpectedly with the exit code " << exit.exit_code << ".";
    }
    return text.str();
}

}  // namespace

std::optional<CrashLine> FindCrashLine(const std::string_view text) {
    std::optional<CrashLine> found;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        if (auto line = ParseCrashLine(text.substr(start, end - start))) {
            found = std::move(line);
        }
        start = end + 1;
    }
    return found;
}

report::Report EngineCrashReport(const std::optional<CrashLine>& crash_line, const EngineExit& exit, const std::filesystem::path& engine_log) {
    const std::string log = engine_log.empty() ? std::string("the log") : "the engine log \"" + engine_log.u8string() + "\"";
    report::Report report {report::Severity::kError, "engine", {}, {}};
    if (crash_line) {
        report.message = "The engine stopped unexpectedly: " + crash_line->message;
        if (report.message.back() != '.') {
            report.message += '.';
        }
        report.hint = (crash_line->hint.empty() ? std::string() : crash_line->hint + " ") + "Details are in " + log + ".";
    } else {
        report.message = ExitDescription(exit);
        report.hint = "The frames received so far stay visible. Details are in " + log + "; press Play to start a new run.";
    }
    return report;
}

}  // namespace vecosim::link
