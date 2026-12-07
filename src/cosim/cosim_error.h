// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_COSIM_ERROR_H_
#define VECOSIM_COSIM_COSIM_ERROR_H_

#include <stdexcept>
#include <string>
#include <utility>

#include "report/report.h"

namespace vecosim::cosim {

/**
 * @brief Base of the co-simulation errors: carries a complete report, so the catcher can submit it unchanged.
 */
class ReportedError : public std::runtime_error {
   public:
    /**
     * @brief Creates the error from a report.
     * @param report The report; its message is also the exception's what().
     */
    explicit ReportedError(report::Report report) : std::runtime_error(report.message), report_(std::move(report)) {}

    /// @return The report describing the problem.
    [[nodiscard]] const report::Report& Report() const noexcept { return report_; }

   private:
    report::Report report_;
};

/**
 * @brief The system cannot run as configured: e.g. fan-in, an invalid step size or a connection to an unknown
 * port. Detected before the run starts.
 */
class ConfigurationError : public ReportedError {
   public:
    using ReportedError::ReportedError;
};

/**
 * @brief A node failed during the run (e.g. FMI status Error or Fatal, or a trace file that cannot be written). The
 * simulation stops cleanly.
 */
class RuntimeError : public ReportedError {
   public:
    using ReportedError::ReportedError;
};

/**
 * @brief Throws a ConfigurationError with severity Error.
 * @param source Report source: the system or the affected node.
 * @param message What is wrong.
 * @param hint How to fix it.
 */
[[noreturn]] inline void ThrowConfigurationError(std::string source, std::string message, std::string hint) {
    throw ConfigurationError(report::Report {report::Severity::kError, std::move(source), std::move(message), std::move(hint)});
}

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_COSIM_ERROR_H_
