// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_REPORT_REPORTER_H_
#define VECOSIM_REPORT_REPORTER_H_

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "report/report.h"

namespace vecosim::report {

/**
 * @brief Central hub of the common error mechanism.
 *
 * Every component submits its reports here; the reporter forwards them to all registered sinks (log file, error
 * dialog, console). Identical reports (same severity, source and message) are forwarded only on their first
 * occurrence and counted afterwards; FlushRepeats() reports the totals. Thread-safe.
 */
class Reporter {
   public:
    /**
     * @brief Registers a sink that receives all following reports.
     * @param sink The sink; must not be null.
     */
    void AddSink(std::shared_ptr<ReportSink> sink);

    /**
     * @brief Submits a report. The first occurrence is forwarded immediately; repeats are only counted.
     * @param report The report.
     */
    void Submit(const Report& report);

    /**
     * @brief Submits a report that occurred several times elsewhere, e.g. the repeat total of another process.
     * Like Submit(), but counts it as the given number of occurrences: the first occurrence of an unknown report is
     * forwarded immediately, and FlushRepeats() reports the total.
     * @param report The report.
     * @param occurrences Number of occurrences; 0 counts as 1.
     */
    void Submit(const Report& report, std::size_t occurrences);

    /**
     * @brief Forwards a summary of every report that occurred more than once since the last flush, then resets the
     * counters. Called e.g. when a trace is closed.
     */
    void FlushRepeats();

   private:
    using Key = std::tuple<Severity, std::string, std::string>;

    struct Entry {
        Report report;
        std::size_t occurrences = 0;
    };

    [[nodiscard]] std::vector<std::shared_ptr<ReportSink>> SinksCopy() const;

    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<ReportSink>> sinks_;
    std::map<Key, Entry> entries_;
};

}  // namespace vecosim::report

#endif  // VECOSIM_REPORT_REPORTER_H_
