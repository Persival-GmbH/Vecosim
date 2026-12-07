// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_CONSOLE_SINK_H_
#define VECOSIM_CLI_CONSOLE_SINK_H_

#include <cstddef>
#include <mutex>
#include <ostream>

#include "report/report.h"

namespace vecosim::cli {

/**
 * @brief Prints reports to the console in headless runs: infos and warnings to the output stream (stdout),
 * errors to the error stream (stderr), one line each in the format of the log file without the timestamp. Thread-safe.
 */
class ConsoleSink final : public report::ReportSink {
   public:
    /**
     * @brief Creates the sink.
     * @param out Receives infos and warnings; must outlive the sink.
     * @param err Receives errors; must outlive the sink.
     * @param minimum Least severity that is printed; errors are always printed.
     */
    ConsoleSink(std::ostream& out, std::ostream& err, report::Severity minimum);

    /**
     * @brief Prints one line for the report, if its severity is at least the minimum.
     * @param report The report.
     * @param occurrences Number of occurrences; values above 1 are printed as a repeat summary.
     */
    void OnReport(const report::Report& report, std::size_t occurrences) override;

   private:
    std::mutex mutex_;
    std::ostream* out_;
    std::ostream* err_;
    report::Severity minimum_;
};

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_CONSOLE_SINK_H_
