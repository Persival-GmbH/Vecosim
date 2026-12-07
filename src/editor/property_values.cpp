// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/property_values.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <string_view>
#include <utility>

#include "cosim/rational.h"
#include "editor/system_view.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {

namespace {

constexpr std::string_view kWhitespace = " \t\r\n";

std::string Quoted(std::string_view text) { return "\"" + std::string(text) + "\""; }

bool EndsWith(const std::string& text, std::string_view suffix) { return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0; }

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return lower;
}

// Why a trimmed text is not a value of a type; empty if it is.
std::string ValueProblem(const ssp::ParameterType type, const std::string& text) {
    switch (type) {
        case ssp::ParameterType::kReal:
            return ssp::ParseReal(text) ? std::string() : Quoted(text) + " is not a number; write e.g. 1.5 or 1e-3.";
        case ssp::ParameterType::kInteger:
            return ssp::ParseInteger(text) ? std::string() : Quoted(text) + " is not a whole number; write e.g. 3.";
        case ssp::ParameterType::kBoolean:
            return ssp::ParseBoolean(text) ? std::string() : Quoted(text) + " is not a Boolean; write true or false.";
        case ssp::ParameterType::kString:
            break;
    }
    return {};
}

ParameterCommit Invalid(std::string problem) {
    ParameterCommit commit;
    commit.action = CommitAction::kInvalid;
    commit.problem = std::move(problem);
    return commit;
}

ParameterCommit Reset(const ParameterRow& row) {
    ParameterCommit commit;
    commit.action = row.modified ? CommitAction::kReset : CommitAction::kNone;
    return commit;
}

ParameterCommit Set(const ParameterRow& row, std::string value, const bool is_path) {
    ParameterCommit commit;
    if (value == row.value && is_path == row.is_path) {
        return commit;  // the value applies already
    }
    commit.action = CommitAction::kSet;
    commit.type = row.value_type;
    commit.value = std::move(value);
    commit.is_path = is_path;
    return commit;
}

}  // namespace

std::string Trimmed(const std::string_view text) {
    const std::size_t first = text.find_first_not_of(kWhitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(kWhitespace);
    return std::string(text.substr(first, last - first + 1));
}

StepSizeCheck CheckStepSize(const std::string_view text) {
    StepSizeCheck check;
    const std::string trimmed = Trimmed(text);
    if (trimmed.empty()) {
        check.valid = true;  // the FMU's default applies
        return check;
    }
    const std::optional<cosim::Rational> step = cosim::Rational::Parse(trimmed);
    if (!step) {
        check.problem = Quoted(trimmed) + R"( is not a step size; write seconds as a decimal or a fraction, e.g. "0.05" or "1/30", or leave it empty for the FMU's default.)";
        return check;
    }
    if (*step <= cosim::Rational()) {
        check.problem = "The step size must be greater than 0 s.";
        return check;
    }
    check.valid = true;
    check.rate = FrequencyText(*step);
    return check;
}

std::optional<std::string> TimeProblem(const std::string_view text) {
    const std::string trimmed = Trimmed(text);
    if (trimmed.empty() || cosim::Rational::Parse(trimmed)) {
        return std::nullopt;
    }
    return Quoted(trimmed) + " is not a time; write seconds, e.g. 10 or 0.5.";
}

std::optional<std::string> AbsolutePath(const std::string& text, const std::filesystem::path& base_directory) {
    std::filesystem::path path = std::filesystem::u8path(text);
    if (!path.is_absolute()) {
        if (base_directory.empty()) {
            return std::nullopt;
        }
        path = base_directory / path;
    }
    return path.lexically_normal().generic_u8string();
}

ParameterCommit CommitParameterText(const ParameterRow& row, const std::string_view text, const std::filesystem::path& base_directory) {
    if (row.value_type != ssp::ParameterType::kString) {
        const std::string trimmed = Trimmed(text);
        if (trimmed.empty()) {
            return Reset(row);
        }
        std::string problem = ValueProblem(row.value_type, trimmed);
        if (!problem.empty()) {
            return Invalid(std::move(problem));
        }
        return Set(row, trimmed, false);
    }
    if (!row.is_path) {
        return Set(row, std::string(text), false);
    }
    const std::string trimmed = Trimmed(text);
    if (trimmed.empty()) {
        return Reset(row);
    }
    if (trimmed == row.value) {
        // A default the FMU suggests as a path, or the absolute path set already, stays as it is.
        return ParameterCommit {};
    }
    const std::optional<std::string> absolute = AbsolutePath(trimmed, base_directory);
    if (!absolute) {
        return Invalid(Quoted(trimmed) + " is a relative path, but the system has no folder yet; enter an absolute path or save the system first.");
    }
    return Set(row, *absolute, true);
}

bool IsFolderParameter(const std::string_view name) {
    const std::string lower = Lower(name);
    constexpr std::array<std::string_view, 3> kSuffixes {"folder", "dir", "directory"};
    return std::any_of(kSuffixes.begin(), kSuffixes.end(), [&lower](const std::string_view suffix) { return EndsWith(lower, suffix); });
}

}  // namespace vecosim::editor
