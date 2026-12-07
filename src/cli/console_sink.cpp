// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/console_sink.h"

#include <string>

#include "report/log_file_sink.h"

namespace vecosim::cli {

ConsoleSink::ConsoleSink(std::ostream& out, std::ostream& err, const report::Severity minimum) : out_(&out), err_(&err), minimum_(minimum) {}

void ConsoleSink::OnReport(const report::Report& report, const std::size_t occurrences) {
    const bool is_error = report.severity == report::Severity::kError;
    if (!is_error && report.severity < minimum_) {
        return;
    }
    const std::string line = report::LogFileSink::FormatReport(report, occurrences);
    const std::lock_guard lock(mutex_);
    // Flushed per line, so that stdout and stderr appear in order and nothing is lost if an FMU crashes the process.
    *(is_error ? err_ : out_) << line << '\n' << std::flush;
}

}  // namespace vecosim::cli
