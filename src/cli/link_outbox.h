// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_LINK_OUTBOX_H_
#define VECOSIM_CLI_LINK_OUTBOX_H_

#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>

#include "link/engine_link.pb.h"
#include "report/report.h"

namespace vecosim::cli {

/**
 * @brief The engine's control messages to the GUI that wait to be sent. Any thread posts; the thread that owns
 * the control socket sends them in order (ZeroMQ sockets belong to one thread).
 *
 * Status messages are never dropped; a Progress that waits right behind another one replaces it. Reports are dropped when too many of them wait (e.g. an FMU that logs in every
 * step while the GUI does not read); the log file still has them, and a Warning tells the GUI how many it missed.
 */
class LinkOutbox {
   public:
    /// Default of the most reports that wait at a time.
    static constexpr std::size_t kDefaultReportLimit = 10000;

    /// @param report_limit The most reports that wait at a time.
    explicit LinkOutbox(std::size_t report_limit = kDefaultReportLimit) : report_limit_(report_limit) {}

    /**
     * @brief Queues a message; never dropped.
     * @param message The message.
     */
    void Post(link::proto::ControlMessage message);

    /**
     * @brief Queues a report; dropped and counted if too many reports wait.
     * @param report The report.
     * @param occurrences Number of identical reports it stands for.
     */
    void PostReport(const report::Report& report, std::size_t occurrences);

    /**
     * @brief Sends the waiting messages in order until one cannot be sent.
     * @param send Sends one message; false if it cannot be sent now, it is tried again by the next call. Called with the
     *        outbox locked, so it must not post.
     * @return True if no message waits any more.
     */
    bool SendPending(const std::function<bool(const link::proto::ControlMessage&)>& send);

    /// @return Whether no message waits.
    [[nodiscard]] bool Empty() const;

   private:
    void AddDropSummary();

    mutable std::mutex mutex_;
    std::deque<link::proto::ControlMessage> messages_;
    std::size_t report_limit_;
    std::size_t waiting_reports_ = 0;
    std::size_t dropped_reports_ = 0;
};

/**
 * @brief A report sink that forwards every report to the GUI through the outbox, next to the
 * engine's own log file.
 */
class ForwardingSink final : public report::ReportSink {
   public:
    /// @param outbox Receives the reports; must outlive the sink.
    explicit ForwardingSink(LinkOutbox& outbox) : outbox_(&outbox) {}

    void OnReport(const report::Report& report, std::size_t occurrences) override;

   private:
    LinkOutbox* outbox_;
};

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_LINK_OUTBOX_H_
