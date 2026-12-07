// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_PROBLEMS_H_
#define VECOSIM_EDITOR_SYSTEM_PROBLEMS_H_

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "editor/fmu_interface_cache.h"
#include "report/report.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor {

/// The interface results read so far, by FMU path as in ssp::SsdComponent::source; FMUs not read yet are missing.
using InterfaceResults = std::map<std::string, InterfaceResult>;

/**
 * @brief A problem of a system with the parts it concerns, so that it can be shown there.
 */
struct SystemProblem {
    report::Report report;  ///< The problem, with a hint.
    /// The components it concerns: one for a problem of a component; every component that uses the FMU file for a
    /// problem of the file, which is listed once however many components use it; none for the system itself.
    std::vector<std::string> components;
    std::string port;                       ///< Port concerned; may be empty.
    std::string parameter;                  ///< Parameter concerned; may be empty.
    std::optional<std::size_t> connection;  ///< Index into ssp::SsdDocument::connections, for problems of a connection.
};

/// Number of problems per severity.
struct ProblemCounts {
    std::size_t errors = 0;    ///< Errors.
    std::size_t warnings = 0;  ///< Warnings.
    std::size_t infos = 0;     ///< Infos.
};

/**
 * @brief Collects the problems of a system: those of CheckSystem() with the interfaces read so far, then those of the FMU files in the
 * order the components use them (the interface's problems, or why it cannot be read). FMU files whose interface has
 * not been read yet contribute nothing.
 * @param document The system.
 * @param results The interface results read so far.
 * @param source Report source of the document's own problems, usually the SSD file.
 * @return The problems.
 */
std::vector<SystemProblem> CollectProblems(const ssp::SsdDocument& document, const InterfaceResults& results, const std::string& source);

/**
 * @brief Counts problems by severity.
 * @param problems The problems.
 * @return The counts.
 */
ProblemCounts CountProblems(const std::vector<SystemProblem>& problems);

/**
 * @brief Summarizes the counts for the status bar, e.g. "2 errors, 1 warning" or "no problems".
 * @param counts The counts.
 * @return The text; infos are included only if there are any.
 */
std::string SummaryText(const ProblemCounts& counts);

/**
 * @brief Returns the problems that concern a component.
 * @param problems All problems.
 * @param component The component name.
 * @return Its problems, in order.
 */
std::vector<SystemProblem> ProblemsOfComponent(const std::vector<SystemProblem>& problems, const std::string& component);

/**
 * @brief Returns the problems that concern a connection.
 * @param problems All problems.
 * @param connection Index into ssp::SsdDocument::connections.
 * @return Its problems, in order.
 */
std::vector<SystemProblem> ProblemsOfConnection(const std::vector<SystemProblem>& problems, std::size_t connection);

/**
 * @brief Returns the highest severity of some problems.
 * @param problems The problems.
 * @return The severity; no value if there are none.
 */
std::optional<report::Severity> WorstSeverity(const std::vector<SystemProblem>& problems);

/**
 * @brief Formats problems as a tooltip: one line per problem with severity, message and hint.
 * @param problems The problems.
 * @return The text; empty if there are none.
 */
std::string ProblemsText(const std::vector<SystemProblem>& problems);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_PROBLEMS_H_
