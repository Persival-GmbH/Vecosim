// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/osi_stream_receiver.h"

#include <exception>
#include <utility>
#include <variant>

#include "net/osi_decoding.h"

namespace vecosim::net {

namespace {

std::string Seconds(const std::chrono::milliseconds duration) {
    constexpr long long kMillisecondsPerSecond = 1000;
    const long long milliseconds = duration.count();
    if (milliseconds % kMillisecondsPerSecond == 0) {
        return std::to_string(milliseconds / kMillisecondsPerSecond) + " s";
    }
    return std::to_string(milliseconds) + " ms";
}

}  // namespace

std::string StatusText(const ReceiverState state, const std::string& endpoint) {
    switch (state) {
        case ReceiverState::kConnecting:
            return "Initializing TCP socket " + endpoint;
        case ReceiverState::kWaiting:
            return "Waiting for first message from TCP socket " + endpoint;
        case ReceiverState::kReceiving:
            return "TCP connected to socket " + endpoint;
        case ReceiverState::kNoData:
            return "No data received from TCP socket " + endpoint;
        case ReceiverState::kFailed:
            return "TCP connection to " + endpoint + " failed";
    }
    return {};
}

OsiStreamReceiver::OsiStreamReceiver(TcpConnectionSettings settings, std::shared_ptr<report::Reporter> reporter, std::unique_ptr<SocketFactory> socket_factory,
                                     ReceiverCallbacks callbacks, const ReceiverTimings timings)
    : settings_(std::move(settings)),
      endpoint_(Endpoint(settings_)),
      reporter_(std::move(reporter)),
      socket_factory_(std::move(socket_factory)),
      callbacks_(std::move(callbacks)),
      timings_(timings),
      thread_(&OsiStreamReceiver::Run, this) {}

OsiStreamReceiver::~OsiStreamReceiver() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    frame_taken_.notify_all();
    thread_.join();
}

std::optional<data::Frame> OsiStreamReceiver::TakeFrame() {
    std::optional<data::Frame> frame;
    {
        const std::lock_guard lock(mutex_);
        frame.swap(frame_);
    }
    frame_taken_.notify_all();
    return frame;
}

void OsiStreamReceiver::Acknowledge() {
    {
        const std::lock_guard lock(mutex_);
        acknowledged_ = true;
    }
    frame_taken_.notify_all();
}

const TcpConnectionSettings& OsiStreamReceiver::Settings() const { return settings_; }

void OsiStreamReceiver::Run() {
    // Nothing may escape the thread, e.g. std::bad_alloc for a huge message; it would terminate Vecosim.
    try {
        Receive();
    } catch (const std::exception& error) {
        Report(report::Severity::kError, std::string("Receiving stopped after an unexpected error: ") + error.what(), "Set the TCP connection again.");
        SetState(ReceiverState::kFailed);
    }
}

void OsiStreamReceiver::Receive() {
    SetState(ReceiverState::kConnecting);
    auto socket = ConnectSocket();
    if (!socket) {
        SetState(ReceiverState::kFailed);
        return;
    }
    SetState(ReceiverState::kWaiting);

    const bool client_server = settings_.pattern == MessagePattern::kClientServer;
    bool request_sent = false;
    bool no_data_reported = false;
    auto last_activity = std::chrono::steady_clock::now();
    while (true) {
        {
            const std::lock_guard lock(mutex_);
            if (stop_) {
                return;
            }
        }
        if (client_server && !request_sent) {
            // If the request cannot be sent, the no-data timeout below replaces the socket.
            request_sent = socket->Send(kReadyRequest);
        }
        std::optional<std::string> message;
        try {
            message = socket->Receive(timings_.poll_interval);
        } catch (const SocketError& error) {
            Report(report::Severity::kError, error.what(), "Set the TCP connection again.");
            SetState(ReceiverState::kFailed);
            return;
        }

        if (!message) {
            if (std::chrono::steady_clock::now() - last_activity < timings_.no_data_timeout) {
                continue;
            }
            last_activity = std::chrono::steady_clock::now();
            if (!no_data_reported) {
                no_data_reported = true;
                // The stream may continue from a restarted sender with another OSI version.
                version_check_.pending = true;
                Report(report::Severity::kWarning, "No data received for " + Seconds(timings_.no_data_timeout) + ".",
                       "Check that the sender is running, binds to " + endpoint_ + " and uses the " + std::string(ToString(settings_.pattern)) +
                           " pattern. Vecosim keeps waiting for data.");
                SetState(ReceiverState::kNoData);
            }
            if (client_server) {
                // A request socket waits forever for the reply to a lost request; a new socket starts over.
                socket.reset();
                socket = ConnectSocket();
                if (!socket) {
                    SetState(ReceiverState::kFailed);
                    return;
                }
                request_sent = false;
            }
            continue;
        }

        request_sent = false;
        last_activity = std::chrono::steady_clock::now();
        if (!HandleMessage(*message, no_data_reported)) {
            continue;
        }
        no_data_reported = false;
        // Waiting for the consumer is no silence of the sender; no request is outstanding meanwhile.
        if (!WaitUntilReadyForNext()) {
            return;
        }
        last_activity = std::chrono::steady_clock::now();
    }
}

std::unique_ptr<MessageSocket> OsiStreamReceiver::ConnectSocket() {
    try {
        auto socket = socket_factory_->Create(settings_.pattern);
        socket->Connect(endpoint_);
        return socket;
    } catch (const SocketError& error) {
        Report(report::Severity::kError, error.what(), "Check the IP address or host name and the port of the TCP connection.");
        return nullptr;
    }
}

bool OsiStreamReceiver::WaitUntilReadyForNext() {
    const bool needs_acknowledgement = settings_.pattern == MessagePattern::kClientServer;
    std::unique_lock lock(mutex_);
    frame_taken_.wait(lock, [this, needs_acknowledgement] { return stop_ || (!frame_.has_value() && (!needs_acknowledgement || acknowledged_)); });
    return !stop_;
}

bool OsiStreamReceiver::HandleMessage(const std::string& message, const bool resumes_after_silence) {
    const std::string type_name(osi::ToString(settings_.type));
    auto decoded = DecodeAndNormalize(message, settings_.type, *pool_, version_check_, *reporter_, endpoint_);
    if (const auto* error = std::get_if<DecodeError>(&decoded)) {
        if (*error == DecodeError::kEmpty) {
            Report(report::Severity::kWarning, "An empty message was received and ignored.", "Check that the sender sends one serialized " + type_name + " per ZeroMQ message.");
        } else {
            Report(report::Severity::kError, "A received message cannot be read as " + type_name + ".",
                   "Check that the sender sends serialized " + type_name + " messages, one per ZeroMQ message, and that the OSI message type of the TCP connection matches.");
        }
        return false;
    }
    auto& [sensor_data, timestamp] = std::get<DecodedMessage>(decoded);

    const auto now = std::chrono::steady_clock::now();
    if (next_index_ == 0) {
        receive_origin_ = now;
    }
    std::int64_t time = 0;
    if (timestamp) {
        // A restarted sender begins again with earlier timestamps.
        if (!time_origin_ || *timestamp < *time_origin_) {
            time_origin_ = timestamp;
        }
        // Unsigned, so that extreme timestamps of a faulty sender wrap instead of overflowing.
        time = static_cast<std::int64_t>(static_cast<std::uint64_t>(*timestamp) - static_cast<std::uint64_t>(*time_origin_));
    } else {
        time = std::chrono::duration_cast<std::chrono::nanoseconds>(now - receive_origin_).count();
    }
    // Reported before the frame is published, so it precedes everything the consumer does with the frame.
    if (resumes_after_silence) {
        Report(report::Severity::kInfo, "Receiving data again.", "");
    }
    {
        const std::lock_guard lock(mutex_);
        acknowledged_ = false;
        frame_ = data::Frame {next_index_, time, std::move(sensor_data)};
    }
    ++next_index_;
    SetState(ReceiverState::kReceiving);
    if (callbacks_.frame_available) {
        callbacks_.frame_available();
    }
    return true;
}

void OsiStreamReceiver::SetState(const ReceiverState state) {
    if (state_ == state) {
        return;
    }
    state_ = state;
    if (callbacks_.state_changed) {
        callbacks_.state_changed(state);
    }
}

void OsiStreamReceiver::Report(const report::Severity severity, const std::string& message, const std::string& hint) const {
    reporter_->Submit(report::Report {severity, endpoint_, message, hint});
}

}  // namespace vecosim::net
