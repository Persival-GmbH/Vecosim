// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/visualizer_node.h"

#include <exception>
#include <stdexcept>
#include <utility>

#include "cosim/cosim_error.h"

namespace vecosim::engine {

namespace {

// How long one attempt of the send thread waits for the receiver, so that it notices an abort in time.
constexpr std::chrono::milliseconds kSendAttempt {100};

// How long the engine thread waits for queue space before it checks for a stop request again.
constexpr std::chrono::milliseconds kSpacePollInterval {50};

}  // namespace

VisualizerNode::VisualizerNode(VisualizerNodeParts parts, report::Reporter& reporter)
    : name_(std::move(parts.name)),
      inputs_(std::move(parts.inputs)),
      sink_(std::move(parts.sink)),
      limits_(parts.limits),
      stop_requested_(std::move(parts.stop_requested)),
      completed_ticks_(std::move(parts.completed_ticks)),
      reporter_(&reporter) {
    if (!sink_ || !stop_requested_ || !completed_ticks_) {
        throw std::invalid_argument("A visualizer node needs a sink, a stop check and a tick counter.");
    }
}

VisualizerNode::~VisualizerNode() { StopSending(); }

void VisualizerNode::Initialize(const cosim::InitContext& /*context*/) {
    if (!sender_.joinable()) {
        sender_ = std::thread([this] { SendLoop(); });
    }
}

std::vector<cosim::OsiBufferPtr> VisualizerNode::FinishInitialization(const std::vector<cosim::OsiBufferPtr>& /*inputs*/) { return {}; }

cosim::StepOutcome VisualizerNode::Step(const std::vector<cosim::OsiBufferPtr>& /*inputs*/, const cosim::Rational& /*time*/, const cosim::Rational& /*step_size*/) { return {}; }

void VisualizerNode::OnMessage(const std::size_t input, const cosim::OsiBufferPtr& message) {
    if (!message) {
        return;  // never passed by the scheduler
    }
    Enqueue(VisualizerItem {input, message->Time(), completed_ticks_() + 1, message});
}

void VisualizerNode::OnTickEnd(const cosim::Rational& time) { Enqueue(VisualizerItem {std::nullopt, time, completed_ticks_() + 1, nullptr}); }

void VisualizerNode::Enqueue(VisualizerItem item) {
    const std::size_t size = item.message ? item.message->Size() : 0;
    std::unique_lock lock(mutex_);
    if (item.message) {
        // Wait while the queue is full; a single message larger than the byte limit still goes into an empty queue.
        const auto full = [this, size] { return queued_messages_ >= limits_.messages || (queued_messages_ > 0 && queued_bytes_ + size > limits_.bytes); };
        while (full() && !failed_ && !abort_) {
            if (stop_requested_()) {
                return;  // the run stops; this tick stays incomplete and has no tick end
            }
            changed_.wait_for(lock, kSpacePollInterval);
        }
    }
    if (failed_) {
        lock.unlock();
        ThrowLinkFailure();
    }
    if (abort_) {
        return;  // shut down already
    }
    if (item.message) {
        queued_messages_ += 1;
        queued_bytes_ += size;
    }
    queue_.push_back(std::move(item));
    lock.unlock();
    changed_.notify_all();
}

void VisualizerNode::SendLoop() noexcept {
    for (;;) {
        VisualizerItem item;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return abort_ || !queue_.empty(); });
            if (abort_) {
                return;
            }
            item = queue_.front();
        }
        const bool sent = SendFront(item);
        {
            const std::lock_guard lock(mutex_);
            if (!sent) {
                return;  // aborted or failed
            }
            queue_.pop_front();
            if (item.message) {
                queued_messages_ -= 1;
                queued_bytes_ -= item.message->Size();
            }
        }
        changed_.notify_all();
    }
}

bool VisualizerNode::SendFront(const VisualizerItem& item) {
    try {
        while (!sink_->Send(item, kSendAttempt)) {
            const std::lock_guard lock(mutex_);
            if (abort_) {
                return false;
            }
        }
        return true;
    } catch (const std::exception& error) {
        try {
            reporter_->Submit(report::Report {report::Severity::kError, name_, std::string("The link to the 3D view failed: ") + error.what(),
                                              "The GUI may have ended; the run stops. See the GUI's log for its side."});
        } catch (...) {
            static_cast<void>(0);  // out of memory while reporting; the run still stops
        }
    } catch (...) {
        try {
            reporter_->Submit(report::Report {report::Severity::kError, name_, "The link to the 3D view failed for an unknown reason.",
                                              "The GUI may have ended; the run stops. See the GUI's log for its side."});
        } catch (...) {
            static_cast<void>(0);  // out of memory while reporting; the run still stops
        }
    }
    {
        const std::lock_guard lock(mutex_);
        failed_ = true;
    }
    changed_.notify_all();
    return false;
}

void VisualizerNode::Shutdown() noexcept {
    if (!sender_.joinable()) {
        return;
    }
    std::size_t unsent = 0;
    {
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock, limits_.drain_timeout, [this] { return queue_.empty() || failed_; });
        unsent = failed_ ? 0 : queued_messages_;
    }
    StopSending();
    if (unsent > 0) {
        try {
            reporter_->Submit(report::Report {report::Severity::kWarning, name_,
                                              std::to_string(unsent) + (unsent == 1 ? " message" : " messages") + " did not reach the 3D view before the run ended.",
                                              "The GUI did not receive them in time; the trace writers have recorded them."});
        } catch (...) {
            static_cast<void>(0);  // best effort
        }
    }
}

void VisualizerNode::StopSending() noexcept {
    {
        const std::lock_guard lock(mutex_);
        abort_ = true;
    }
    changed_.notify_all();
    if (sender_.joinable()) {
        sender_.join();
    }
}

void VisualizerNode::ThrowLinkFailure() const {
    throw cosim::RuntimeError(report::Report {report::Severity::kError, name_, "The run stops because the link to the 3D view failed.", "See the error reported before."});
}

}  // namespace vecosim::engine
