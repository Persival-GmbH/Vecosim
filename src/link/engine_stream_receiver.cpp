// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/engine_stream_receiver.h"

#include <cstddef>
#include <exception>
#include <mutex>
#include <utility>
#include <variant>

#include "link/engine_link.h"

namespace vecosim::link {

namespace {

constexpr const char* kEngineSource = "engine";

// How long one poll of the data socket waits.
constexpr std::chrono::milliseconds kPoll {20};

// A frame has its header and the OSI message, a tick end only its header.
constexpr std::size_t kFrameParts = 2;
constexpr std::size_t kTickEndParts = 1;

const char* const kProtocolHint = "The engine does not belong to this Vecosim, or another program sends to its port; reinstall Vecosim if this repeats.";

}  // namespace

EngineStreamReceiver::EngineStreamReceiver(std::unique_ptr<net::MessageSocket> socket, const SessionToken token, std::shared_ptr<report::Reporter> reporter, Notify notify,
                                           Decoder decoder)
    : socket_(std::move(socket)),
      endpoint_(socket_->LastEndpoint()),
      token_(token),
      reporter_(std::move(reporter)),
      notify_(std::move(notify)),
      decoder_(decoder ? std::move(decoder) : Decoder(&net::Decode)),
      last_message_(std::chrono::steady_clock::now()) {
    for (std::size_t i = 0; i < kDecodeThreads; ++i) {
        workers_.emplace_back([this] { DecodeLoop(); });
    }
    thread_ = std::thread([this] { Loop(); });
}

EngineStreamReceiver::~EngineStreamReceiver() {
    {
        const std::lock_guard lock(queue_mutex_);
        stop_ = true;
    }
    work_.notify_all();
    space_.notify_all();
    thread_.join();
    for (auto& worker : workers_) {
        worker.join();
    }
}

void EngineStreamReceiver::SetStreams(const std::vector<proto::StreamInfo>& streams) {
    const std::lock_guard lock(mutex_);
    streams_.clear();
    for (const auto& stream : streams) {
        Stream entry;
        entry.name = stream.producer_node() + "." + stream.producer_port();
        entry.type = osi::MessageTypeFromName(stream.message_type()).value_or(osi::OsiMessageType::kSensorData);
        entry.pool = osi::MessageArenaPool::Create();
        streams_.emplace(stream.input(), std::move(entry));
    }
}

std::optional<FrameSetUpdate> EngineStreamReceiver::TakeUpdate() {
    const std::lock_guard lock(mutex_);
    std::optional<FrameSetUpdate> update;
    update.swap(update_);
    return update;
}

std::chrono::steady_clock::time_point EngineStreamReceiver::LastMessageTime() const {
    const std::lock_guard lock(mutex_);
    return last_message_;
}

void EngineStreamReceiver::Loop() {
    while (true) {
        {
            // Lossless backpressure: nothing is read while the bound is reached, so the engine waits.
            std::unique_lock lock(queue_mutex_);
            space_.wait(lock, [this] { return stop_ || in_flight_ < kMaximumInFlightMessages; });
            if (stop_) {
                return;
            }
        }
        try {
            std::optional<std::vector<std::string>> parts = socket_->ReceiveParts(kPoll);
            if (parts) {
                {
                    const std::lock_guard lock(mutex_);
                    last_message_ = std::chrono::steady_clock::now();
                }
                Handle(*parts);
            }
        } catch (const std::exception& error) {
            {
                // Everything received before the failure is applied first.
                std::unique_lock lock(queue_mutex_);
                space_.wait(lock, [this] { return stop_ || failed_ || in_flight_ == 0; });
            }
            Fail(error.what());
            return;
        }
        if (failed_) {
            return;
        }
    }
}

void EngineStreamReceiver::DecodeLoop() {
    std::unique_lock lock(queue_mutex_);
    while (true) {
        Pending* pending = nullptr;
        work_.wait(lock, [this, &pending] {
            if (stop_) {
                return true;
            }
            for (const auto& entry : queue_) {
                if (entry->state == Pending::State::kWaiting) {
                    pending = entry.get();
                    return true;
                }
            }
            return false;
        });
        if (stop_) {
            return;
        }
        pending->state = Pending::State::kDecoding;
        lock.unlock();
        // The element stays in place while it is kDecoding: it is applied only once it is kReady.
        std::variant<net::DecodedMessage, net::DecodeError> decoded = net::DecodeError::kUnreadable;
        try {
            decoded = decoder_(pending->bytes, pending->type, *pending->pool);
        } catch (...) {
            // E.g. std::bad_alloc for a huge message: the message is skipped with the Warning of an undecodable one.
            decoded = net::DecodeError::kUnreadable;
        }
        lock.lock();
        pending->decoded = std::move(decoded);
        pending->bytes = std::string();
        pending->state = Pending::State::kReady;
        ApplyReady(lock);
    }
}

void EngineStreamReceiver::Handle(std::vector<std::string>& parts) {
    // Checked before decoding: a real header is small, so anything larger is no header of this protocol.
    if (parts.empty() || parts.front().size() > kMaximumHeaderSize) {
        Warn("A message on the engine's data port was dropped: its header is too large.", kProtocolHint);
        return;
    }
    const std::optional<proto::DataHeader> header = DecodeDataHeader(parts.front());
    if (!header) {
        Warn("A message on the engine's data port was dropped: its header cannot be read.", kProtocolHint);
        return;
    }
    if (!token_.Matches(header->token())) {
        Warn("A message from another program on the engine's data port was ignored.",
             "Another program on this computer sends to the data port of the engine; the simulation is not affected. If this repeats, find and close that program.");
        return;
    }
    if (header->has_frame() && parts.size() == kFrameParts) {
        HandleFrame(header->frame(), std::move(parts.back()));
    } else if (header->has_tick_end() && parts.size() == kTickEndParts) {
        HandleTickEnd(header->tick_end());
    } else {
        Warn("A message on the engine's data port was dropped: its parts do not match its header.", kProtocolHint);
    }
}

void EngineStreamReceiver::HandleFrame(const proto::FrameHeader& header, std::string bytes) {
    const std::optional<cosim::Rational> time = FromProto(header.time());
    auto pending = std::make_unique<Pending>();
    bool known = false;
    {
        const std::lock_guard lock(mutex_);
        if (const auto it = streams_.find(header.input()); it != streams_.end()) {
            known = true;
            pending->name = it->second.name;
            pending->type = it->second.type;
            pending->pool = it->second.pool;
        }
    }
    if (!known || !time) {
        Warn("A message on the engine's data port was dropped: it names no stream of the visualizer or has no valid time.", kProtocolHint);
        return;
    }
    pending->state = Pending::State::kWaiting;
    pending->input = header.input();
    pending->tick = header.tick();
    pending->time = *time;
    pending->bytes = std::move(bytes);
    Enqueue(std::move(pending));
}

void EngineStreamReceiver::HandleTickEnd(const proto::TickEnd& tick_end) {
    const std::optional<cosim::Rational> time = FromProto(tick_end.time());
    if (!time) {
        Warn("A tick end on the engine's data port was dropped: it has no valid time.", kProtocolHint);
        return;
    }
    auto pending = std::make_unique<Pending>();
    pending->tick_end = true;
    pending->tick = tick_end.tick();
    pending->time = *time;
    Enqueue(std::move(pending));
}

void EngineStreamReceiver::Enqueue(std::unique_ptr<Pending> pending) {
    std::unique_lock lock(queue_mutex_);
    const bool waits_for_worker = pending->state == Pending::State::kWaiting;
    queue_.push_back(std::move(pending));
    ++in_flight_;
    if (waits_for_worker) {
        work_.notify_one();
    } else {
        ApplyReady(lock);
    }
}

void EngineStreamReceiver::ApplyReady(std::unique_lock<std::mutex>& lock) {
    // Whoever applies takes every ready message at the head; a message that gets ready meanwhile is seen after the lock
    // is taken again, so nothing is left behind and the order is kept.
    if (applying_) {
        return;
    }
    applying_ = true;
    while (!stop_ && !failed_ && !queue_.empty() && queue_.front()->state == Pending::State::kReady) {
        std::unique_ptr<Pending> pending = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        try {
            Apply(*pending);
        } catch (const std::exception& error) {
            Fail(error.what());
        } catch (...) {
            Fail("unknown error");
        }
        pending.reset();
        lock.lock();
        --in_flight_;
        space_.notify_all();
    }
    applying_ = false;
}

void EngineStreamReceiver::Apply(Pending& pending) {
    if (pending.tick_end) {
        ApplyTickEnd(pending);
    } else {
        ApplyFrame(pending);
    }
}

void EngineStreamReceiver::ApplyFrame(Pending& pending) {
    if (pending.tick != collecting_tick_) {
        // The previous tick ended without TickEnd (interrupted): its messages are incomplete.
        collecting_.clear();
        collecting_tick_ = pending.tick;
    }
    auto* message = std::get_if<net::DecodedMessage>(&pending.decoded);
    if (message == nullptr) {
        reporter_->Submit({report::Severity::kWarning, pending.name, "A " + std::string(osi::ToString(pending.type)) + " message of this stream cannot be decoded and was skipped.",
                           "Check that the component writes valid OSI " + std::string(osi::ToString(pending.type)) + " messages to this output."});
        return;
    }
    // The version check runs once per stream, in receive order.
    net::VersionCheck version_check {false};
    {
        const std::lock_guard lock(mutex_);
        if (const auto it = streams_.find(pending.input); it != streams_.end() && it->second.pool == pending.pool) {
            version_check = it->second.version_check;
            it->second.version_check.pending = false;
        }
    }
    net::CheckVersionIfPending(*message->sensor_data, pending.type, version_check, *reporter_, pending.name);
    collecting_[pending.input] = LiveFrame {pending.time, pending.tick, std::move(message->sensor_data)};
}

void EngineStreamReceiver::ApplyTickEnd(const Pending& pending) {
    if (pending.tick != collecting_tick_ || collecting_.empty()) {
        collecting_.clear();
        return;
    }
    bool was_empty = false;
    // The messages this update replaces; released after the lock, since releasing a large message takes a while.
    std::vector<LiveFrame> replaced;
    replaced.reserve(2 * collecting_.size());
    {
        const std::lock_guard lock(mutex_);
        was_empty = !update_.has_value();
        if (!update_) {
            update_.emplace();
        }
        update_->tick = pending.tick;
        update_->time = pending.time;
        for (auto& [input, frame] : collecting_) {
            update_->messages.push_back(InputFrame {input, frame});
            std::swap(update_->frames[input], frame);
            replaced.push_back(std::move(frame));
        }
        auto& messages = update_->messages;
        if (messages.size() > kMaximumUpdateMessages) {
            const auto dropped = static_cast<std::ptrdiff_t>(messages.size() - kMaximumUpdateMessages);
            for (auto it = messages.begin(); it != messages.begin() + dropped; ++it) {
                replaced.push_back(std::move(it->frame));
            }
            messages.erase(messages.begin(), messages.begin() + dropped);
        }
    }
    collecting_.clear();
    if (was_empty && notify_) {
        notify_();
    }
}

void EngineStreamReceiver::Fail(const std::string& what) noexcept {
    if (failed_.exchange(true)) {
        return;
    }
    // Nothing may escape a thread of the receiver; the failure itself is already recorded in failed_.
    try {
        reporter_->Submit(
            {report::Severity::kError, kEngineSource, "The data channel of the engine failed: " + what, "Stop the run and start it again; if this repeats, restart Vecosim."});
    } catch (...) {  // NOLINT(bugprone-empty-catch): Failed() still tells the GUI
    }
    // Only now: the GUI may act on Failed() at once and relies on the report being there (e.g. in the log).
    failure_reported_ = true;
    try {
        if (notify_) {
            notify_();
        }
    } catch (...) {  // NOLINT(bugprone-empty-catch): Failed() still tells the GUI
    }
}

void EngineStreamReceiver::Warn(const std::string& message, const std::string& hint) { reporter_->Submit({report::Severity::kWarning, kEngineSource, message, hint}); }

}  // namespace vecosim::link
