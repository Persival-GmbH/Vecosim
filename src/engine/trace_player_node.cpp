// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/trace_player_node.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "cosim/cosim_error.h"
#include "cosim/system_model.h"
#include "osi/message_header.h"
#include "osi/trace_reader.h"
#include "ssp/ssd_document.h"

namespace vecosim::engine {

namespace {

constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;

cosim::Rational SecondsFromNanoseconds(const std::int64_t nanoseconds) { return {nanoseconds, kNanosecondsPerSecond}; }

// The median of the positive intervals between consecutive timestamps, in nanoseconds; no value if there is none.
std::optional<std::int64_t> MedianInterval(const std::vector<std::optional<std::int64_t>>& timestamps) {
    std::vector<std::int64_t> intervals;
    for (std::size_t index = 1; index < timestamps.size(); ++index) {
        const std::optional<std::int64_t>& previous = timestamps[index - 1];
        const std::optional<std::int64_t>& current = timestamps[index];
        if (previous.has_value() && current.has_value() && *current > *previous) {
            intervals.push_back(*current - *previous);
        }
    }
    if (intervals.empty()) {
        return std::nullopt;
    }
    const auto middle = intervals.begin() + static_cast<std::ptrdiff_t>(intervals.size() / 2);
    std::nth_element(intervals.begin(), middle, intervals.end());
    return *middle;
}

}  // namespace

TracePlayerNode::TracePlayerNode(std::string name, std::unique_ptr<TraceSource> source, const std::optional<cosim::Rational>& step_size, report::Reporter& reporter)
    : name_(std::move(name)), source_(std::move(source)), reporter_(&reporter) {
    std::vector<Read> sample;
    while (sample.size() <= kIntervalSampleSize) {
        std::optional<Read> message = ReadNext();
        if (!message) {
            break;
        }
        sample.push_back(std::move(*message));
    }
    if (sample.empty()) {
        throw osi::TraceError(source_->Description() + " has no messages.");
    }
    ChooseTiming(sample, step_size);
    for (Read& message : sample) {
        Enqueue(std::move(message));
    }
}

std::vector<cosim::PortDescriptor> TracePlayerNode::Outputs() const {
    return {cosim::PortDescriptor {std::string(ssp::kTracePlayerOutput), std::string(osi::ToString(source_->MessageType()))}};
}

std::optional<TracePlayerNode::Read> TracePlayerNode::ReadNext() {
    if (exhausted_) {
        return std::nullopt;
    }
    std::optional<std::string> data = source_->Next();
    if (!data) {
        exhausted_ = true;
        return std::nullopt;
    }
    const std::optional<osi::MessageHeader> header = osi::ScanMessageHeader(data->data(), data->size(), source_->MessageType());
    if (!header) {
        throw osi::TraceError("Message " + std::to_string(read_count_ + 1) + " of " + source_->Description() + " is not a valid " +
                              std::string(osi::ToString(source_->MessageType())) + " message.");
    }
    ++read_count_;
    return Read {std::move(*data), header->timestamp};
}

void TracePlayerNode::ChooseTiming(const std::vector<Read>& sample, const std::optional<cosim::Rational>& step_size) {
    std::vector<std::optional<std::int64_t>> timestamps;
    timestamps.reserve(sample.size());
    for (const Read& message : sample) {
        timestamps.push_back(message.timestamp);
    }
    const std::optional<std::int64_t> interval = MedianInterval(timestamps);
    // A single message is played at its own time; several need increasing timestamps to be played by them.
    by_timestamps_ = sample.front().timestamp.has_value() && (sample.size() == 1 || interval.has_value());
    if (by_timestamps_) {
        first_timestamp_ = sample.front().timestamp.value_or(0);
        last_timestamp_ = first_timestamp_;
    }
    if (step_size && *step_size > cosim::Rational()) {
        period_ = *step_size;
    } else if (interval) {
        period_ = SecondsFromNanoseconds(*interval);
    } else {
        period_ = cosim::DefaultStepSize();
    }
    if (!by_timestamps_ && sample.size() > 1) {
        reporter_->Submit(report::Report {report::Severity::kInfo, name_,
                                          source_->Description() + " has no increasing timestamps; one message is played per step of " + cosim::FormatSeconds(period_) + ".", ""});
    }
}

void TracePlayerNode::Enqueue(Read message) {
    cosim::Rational time;
    if (!by_timestamps_) {
        time = cosim::Rational(static_cast<std::int64_t>(enqueued_count_)) * period_;
    } else if (message.timestamp && *message.timestamp >= last_timestamp_) {
        last_timestamp_ = *message.timestamp;
        time = SecondsFromNanoseconds(*message.timestamp - first_timestamp_);
    } else {
        time = last_time_;
        if (!reported_out_of_order_) {
            reported_out_of_order_ = true;
            reporter_->Submit(report::Report {report::Severity::kWarning, name_,
                                              "Message " + std::to_string(enqueued_count_ + 1) + " of " + source_->Description() +
                                                  (message.timestamp ? " has a timestamp earlier than the message before." : " has no timestamp."),
                                              "Such messages are played together with the message before, so only the later one is sent."});
        }
    }
    last_time_ = time;
    ++enqueued_count_;
    pending_.push_back(Pending {std::move(message.data), time});
}

void TracePlayerNode::Refill() {
    try {
        while (pending_.empty() && !exhausted_) {
            std::optional<Read> message = ReadNext();
            if (message) {
                Enqueue(std::move(*message));
            }
        }
    } catch (const std::exception& error) {
        Fail(error.what());
    }
}

void TracePlayerNode::Initialize(const cosim::InitContext& context) { start_time_ = context.start_time; }

std::vector<cosim::OsiBufferPtr> TracePlayerNode::FinishInitialization(const std::vector<cosim::OsiBufferPtr>& /*inputs*/) {
    // The first message is due at the start time, so it is the initial output and also the output of the first step.
    const Pending& first = pending_.front();
    current_ = cosim::OsiBuffer::CopyOf(first.data.data(), first.data.size(), start_time_);
    pending_.pop_front();
    ++played_count_;
    Refill();
    return {current_};
}

cosim::StepOutcome TracePlayerNode::Step(const std::vector<cosim::OsiBufferPtr>& /*inputs*/, const cosim::Rational& time, const cosim::Rational& /*step_size*/) {
    const cosim::Rational elapsed = time - start_time_;
    std::optional<std::string> latest;
    while (!pending_.empty() && pending_.front().time <= elapsed) {
        latest = std::move(pending_.front().data);
        pending_.pop_front();
        Refill();
    }
    if (latest) {
        current_ = cosim::OsiBuffer::CopyOf(latest->data(), latest->size(), time);
        ++played_count_;
    }
    cosim::StepOutcome outcome;
    outcome.status = pending_.empty() ? cosim::StepStatus::kFinished : cosim::StepStatus::kOk;
    outcome.outputs = {current_};
    return outcome;
}

void TracePlayerNode::Shutdown() noexcept {
    try {
        const std::string skipped = enqueued_count_ - pending_.size() > played_count_
                                        ? " (" + std::to_string(enqueued_count_ - pending_.size() - played_count_) + " skipped, because a later message was due in the same step)"
                                        : std::string();
        reporter_->Submit(
            report::Report {report::Severity::kInfo, name_, "Played " + std::to_string(played_count_) + " messages" + skipped + " of " + source_->Description() + ".", ""});
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch): the summary is best effort; Shutdown() must not throw
    }
}

void TracePlayerNode::Fail(const std::string& message) const {
    throw cosim::RuntimeError(report::Report {report::Severity::kError, name_, message, "Check the trace file; it may be damaged or still being written."});
}

}  // namespace vecosim::engine
