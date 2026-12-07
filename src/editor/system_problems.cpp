// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_problems.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "editor/system_checks.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {

namespace {

std::string Counted(const std::size_t count, const std::string& singular) { return std::to_string(count) + " " + singular + (count == 1 ? "" : "s"); }

}  // namespace

std::vector<SystemProblem> CollectProblems(const ssp::SsdDocument& document, const InterfaceResults& results, const std::string& source) {
    std::vector<SystemProblem> problems;
    InterfaceMap interfaces;
    for (const auto& [file, result] : results) {
        if (result.fmu_interface) {
            interfaces.emplace(file, result.fmu_interface);
        }
    }
    for (auto& issue : CheckSystem(document, interfaces, source)) {
        SystemProblem problem;
        problem.report = std::move(issue.report);
        if (!issue.component.empty()) {
            problem.components.push_back(std::move(issue.component));
        }
        problem.port = std::move(issue.port);
        problem.parameter = std::move(issue.parameter);
        problem.connection = issue.connection;
        problems.push_back(std::move(problem));
    }
    // the problems of an FMU file are listed once, for all components that use it.
    std::vector<std::string> files;
    std::map<std::string, std::vector<std::string>> users;
    for (const auto& component : document.components) {
        if (component.kind != cosim::NodeKind::kFmu || component.source.empty()) {
            continue;
        }
        auto& names = users[component.source];
        if (names.empty()) {
            files.push_back(component.source);
        }
        names.push_back(component.name);
    }
    for (const auto& file : files) {
        const auto result = results.find(file);
        if (result == results.end()) {
            continue;
        }
        std::vector<report::Report> reports;
        if (result->second.error) {
            reports.push_back(*result->second.error);
        } else if (result->second.fmu_interface) {
            reports = result->second.fmu_interface->problems;
        }
        for (auto& report : reports) {
            SystemProblem problem;
            problem.report = std::move(report);
            problem.components = users.at(file);
            problems.push_back(std::move(problem));
        }
    }
    return problems;
}

ProblemCounts CountProblems(const std::vector<SystemProblem>& problems) {
    ProblemCounts counts;
    for (const auto& problem : problems) {
        switch (problem.report.severity) {
            case report::Severity::kError:
                ++counts.errors;
                break;
            case report::Severity::kWarning:
                ++counts.warnings;
                break;
            case report::Severity::kInfo:
                ++counts.infos;
                break;
        }
    }
    return counts;
}

std::string SummaryText(const ProblemCounts& counts) {
    if (counts.errors == 0 && counts.warnings == 0 && counts.infos == 0) {
        return "no problems";
    }
    std::string text = Counted(counts.errors, "error") + ", " + Counted(counts.warnings, "warning");
    if (counts.infos > 0) {
        text += ", " + Counted(counts.infos, "info");
    }
    return text;
}

std::vector<SystemProblem> ProblemsOfComponent(const std::vector<SystemProblem>& problems, const std::string& component) {
    std::vector<SystemProblem> found;
    std::copy_if(problems.begin(), problems.end(), std::back_inserter(found),
                 [&component](const SystemProblem& problem) { return std::find(problem.components.begin(), problem.components.end(), component) != problem.components.end(); });
    return found;
}

std::vector<SystemProblem> ProblemsOfConnection(const std::vector<SystemProblem>& problems, const std::size_t connection) {
    std::vector<SystemProblem> found;
    std::copy_if(problems.begin(), problems.end(), std::back_inserter(found), [connection](const SystemProblem& problem) { return problem.connection == connection; });
    return found;
}

std::optional<report::Severity> WorstSeverity(const std::vector<SystemProblem>& problems) {
    std::optional<report::Severity> worst;
    for (const auto& problem : problems) {
        if (!worst || static_cast<int>(problem.report.severity) > static_cast<int>(*worst)) {
            worst = problem.report.severity;
        }
    }
    return worst;
}

std::string ProblemsText(const std::vector<SystemProblem>& problems) {
    std::string text;
    for (const auto& problem : problems) {
        if (!text.empty()) {
            text += '\n';
        }
        text += std::string(report::ToString(problem.report.severity)) + ": " + problem.report.message;
        if (!problem.report.hint.empty()) {
            text += " " + problem.report.hint;
        }
    }
    return text;
}

}  // namespace vecosim::editor
