// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_LOAD_ERROR_H_
#define VECOSIM_FMI_LOAD_ERROR_H_

#include <stdexcept>
#include <string>
#include <utility>

#include "report/report.h"

namespace vecosim::fmi {

/**
 * @brief An FMU cannot be loaded: the archive, its model description or its content is invalid.
 *
 * Carries a complete report (severity Error, the FMU file as source, a message and a hint), so the caller can submit
 * it to the reporter unchanged.
 */
class LoadError : public std::runtime_error {
   public:
    /**
     * @brief Creates the error from a report.
     * @param report The report; its message is also the exception's what().
     */
    explicit LoadError(report::Report report) : std::runtime_error(report.message), report_(std::move(report)) {}

    /// @return The report describing the problem.
    [[nodiscard]] const report::Report& Report() const noexcept { return report_; }

   private:
    report::Report report_;
};

/**
 * @brief Throws a LoadError with severity Error.
 * @param source Report source, usually the FMU file.
 * @param message What is wrong.
 * @param hint How to fix it.
 */
[[noreturn]] inline void ThrowLoadError(const std::string& source, std::string message, std::string hint) {
    throw LoadError(report::Report {report::Severity::kError, source, std::move(message), std::move(hint)});
}

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_LOAD_ERROR_H_
