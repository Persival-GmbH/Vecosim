// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/link_outbox.h"

#include <string>
#include <utility>

#include "link/engine_link.h"

namespace vecosim::cli {

void LinkOutbox::Post(link::proto::ControlMessage message) {
    const std::lock_guard lock(mutex_);
    // A waiting Progress is replaced by a newer one, so a GUI that does not read cannot make the outbox grow with them.
    if (message.has_progress() && !messages_.empty() && messages_.back().has_progress()) {
        messages_.back() = std::move(message);
        return;
    }
    messages_.push_back(std::move(message));
}

void LinkOutbox::PostReport(const report::Report& report, const std::size_t occurrences) {
    link::proto::ControlMessage message;
    *message.mutable_report() = link::ToProto(report, occurrences);
    const std::lock_guard lock(mutex_);
    if (waiting_reports_ >= report_limit_) {
        dropped_reports_ += 1;
        return;
    }
    waiting_reports_ += 1;
    messages_.push_back(std::move(message));
}

bool LinkOutbox::SendPending(const std::function<bool(const link::proto::ControlMessage&)>& send) {
    const std::lock_guard lock(mutex_);
    if (dropped_reports_ > 0 && waiting_reports_ < report_limit_ / 2) {
        AddDropSummary();
    }
    while (!messages_.empty()) {
        if (!send(messages_.front())) {
            return false;
        }
        if (messages_.front().has_report()) {
            waiting_reports_ -= 1;
        }
        messages_.pop_front();
    }
    return true;
}

bool LinkOutbox::Empty() const {
    const std::lock_guard lock(mutex_);
    return messages_.empty() && dropped_reports_ == 0;
}

void LinkOutbox::AddDropSummary() {
    const report::Report summary {report::Severity::kWarning, "engine", std::to_string(dropped_reports_) + " messages of the engine were not shown, because too many were waiting.",
                                  "The engine's log file has all of them."};
    link::proto::ControlMessage message;
    *message.mutable_report() = link::ToProto(summary, 1);
    messages_.push_back(std::move(message));
    waiting_reports_ += 1;
    dropped_reports_ = 0;
}

void ForwardingSink::OnReport(const report::Report& report, const std::size_t occurrences) { outbox_->PostReport(report, occurrences); }

}  // namespace vecosim::cli
