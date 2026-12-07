// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_COLLECTING_REPORTER_H_
#define VECOSIM_TESTS_SUPPORT_COLLECTING_REPORTER_H_

#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

#include "report/reporter.h"

namespace vecosim::test {

/// Collects all reports forwarded by a reporter.
class CollectingSink final : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        const std::lock_guard lock(mutex_);
        reports_.push_back(report);
    }

    std::vector<report::Report> Reports() const {
        const std::lock_guard lock(mutex_);
        return reports_;
    }

    /// Number of reports of a severity.
    std::size_t Count(const report::Severity severity) const {
        const std::lock_guard lock(mutex_);
        return static_cast<std::size_t>(std::count_if(reports_.begin(), reports_.end(), [severity](const report::Report& report) { return report.severity == severity; }));
    }

   private:
    mutable std::mutex mutex_;
    std::vector<report::Report> reports_;
};

/// A reporter with a collecting sink.
struct CollectingReporter {
    CollectingReporter() { reporter.AddSink(sink); }

    report::Reporter reporter;
    std::shared_ptr<CollectingSink> sink = std::make_shared<CollectingSink>();
};

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_COLLECTING_REPORTER_H_
