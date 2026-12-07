// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/reporter.h"

#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace vecosim::report {

std::string_view ToString(const Severity severity) {
    switch (severity) {
        case Severity::kInfo:
            return "Info";
        case Severity::kWarning:
            return "Warning";
        case Severity::kError:
            return "Error";
    }
    return "Unknown";
}

std::string ErrorText(const std::error_code& error) {
    std::string text = error.message();
    const auto end = text.find_last_not_of(". \t\r\n");
    text.erase(end == std::string::npos ? 0 : end + 1);
    return text;
}

void Reporter::AddSink(std::shared_ptr<ReportSink> sink) {
    if (!sink) {
        throw std::invalid_argument("Reporter::AddSink: sink must not be null");
    }
    const std::lock_guard lock(mutex_);
    sinks_.push_back(std::move(sink));
}

void Reporter::Submit(const Report& report) { Submit(report, 1); }

void Reporter::Submit(const Report& report, const std::size_t occurrences) {
    {
        const std::lock_guard lock(mutex_);
        Entry& entry = entries_[Key {report.severity, report.source, report.message}];
        const bool known = entry.occurrences > 0;
        entry.occurrences += occurrences > 0 ? occurrences : 1;
        if (known) {
            return;
        }
        entry.report = report;
    }
    // Sinks are called without holding the lock, so a sink may submit reports itself.
    for (const auto& sink : SinksCopy()) {
        sink->OnReport(report, 1);
    }
}

void Reporter::FlushRepeats() {
    std::vector<Entry> repeated;
    {
        const std::lock_guard lock(mutex_);
        for (const auto& [key, entry] : entries_) {
            if (entry.occurrences > 1) {
                repeated.push_back(entry);
            }
        }
        entries_.clear();
    }
    const auto sinks = SinksCopy();
    for (const auto& entry : repeated) {
        for (const auto& sink : sinks) {
            sink->OnReport(entry.report, entry.occurrences);
        }
    }
}

std::vector<std::shared_ptr<ReportSink>> Reporter::SinksCopy() const {
    const std::lock_guard lock(mutex_);
    return sinks_;
}

}  // namespace vecosim::report
