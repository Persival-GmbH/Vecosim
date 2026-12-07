// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_REPORT_REPORT_H_
#define VECOSIM_REPORT_REPORT_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace vecosim::report {

/**
 * @brief Severity of a report.
 */
enum class Severity : std::uint8_t {
    kInfo,     ///< Information; the run continues.
    kWarning,  ///< Something is wrong, but the run continues.
    kError     ///< The action or run cannot continue.
};

/**
 * @brief Returns the display name of a severity, e.g. "Warning".
 * @param severity The severity.
 * @return The display name.
 */
std::string_view ToString(Severity severity);

/**
 * @brief Returns the message of a system error so that it can stand inside a sentence: without the final period and
 * line break that Windows' messages have, e.g. "Access is denied" instead of "Access is denied.".
 * @param error The error.
 * @return The message.
 */
std::string ErrorText(const std::error_code& error);

/**
 * @brief A problem or notice reported through the common error mechanism.
 */
struct Report {
    Severity severity = Severity::kInfo;  ///< Severity of the report.
    std::string source;                   ///< Affected node, file or stream.
    std::string message;                  ///< What happened.
    std::string hint;                     ///< How to fix it; may be empty for pure information.
};

/**
 * @brief Receiver of reports, e.g. a log file or an error dialog.
 */
class ReportSink {
   public:
    ReportSink() = default;
    virtual ~ReportSink() = default;
    ReportSink(const ReportSink&) = delete;
    ReportSink(ReportSink&&) = delete;
    ReportSink& operator=(const ReportSink&) = delete;
    ReportSink& operator=(ReportSink&&) = delete;

    /**
     * @brief Called for the first occurrence of a report and for the summary of repeated reports.
     *
     * May be called from any thread.
     *
     * @param report The report.
     * @param occurrences 1 for the first occurrence; the total number of occurrences for a repeat summary.
     */
    virtual void OnReport(const Report& report, std::size_t occurrences) = 0;
};

}  // namespace vecosim::report

#endif  // VECOSIM_REPORT_REPORT_H_
