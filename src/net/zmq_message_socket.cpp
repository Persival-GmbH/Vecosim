// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <zmq.hpp>

#include "net/message_socket.h"

namespace vecosim::net {

namespace {

// Larger messages are refused, so a faulty sender cannot exhaust the memory; OSI messages are far smaller.
constexpr std::int64_t kMaximumMessageSize = std::int64_t {1} << 30;

// Control messages are small; a larger one is refused, also from a stray local peer.
constexpr std::int64_t kMaximumControlMessageSize = std::int64_t {1} << 20;

// How a socket is set up.
struct SocketOptions {
    zmq::socket_type type = zmq::socket_type::pull;
    bool sends = false;                                       // Send() and SendParts() are allowed
    bool conflate = false;                                    // keep only the newest message (single-part messages only)
    std::chrono::milliseconds linger {0};                     // ZMQ_LINGER
    std::optional<int> high_water_mark;                       // ZMQ_SNDHWM and ZMQ_RCVHWM; none: ZeroMQ's default
    std::int64_t maximum_message_size = kMaximumMessageSize;  // ZMQ_MAXMSGSIZE
    bool router_mandatory = false;                            // ZMQ_ROUTER_MANDATORY: sending to an unknown peer fails
    std::optional<std::size_t> maximum_parts;                 // longer received messages are dropped; none: any
};

SocketOptions OptionsOf(const MessagePattern pattern) {
    SocketOptions options;
    if (pattern == MessagePattern::kPushPull) {
        // Only the newest message is kept; valid for single-part messages, which is the wire format.
        options.conflate = true;
    } else {
        options.type = zmq::socket_type::req;
        options.sends = true;
    }
    return options;
}

SocketOptions OptionsOf(const EngineSocket socket) {
    SocketOptions options;
    switch (socket) {
        case EngineSocket::kGuiControl:
            options.type = zmq::socket_type::router;
            options.sends = true;
            options.maximum_message_size = kMaximumControlMessageSize;
            options.router_mandatory = true;
            options.maximum_parts = 2;  // routing ID and control message
            break;
        case EngineSocket::kEngineControl:
            options.type = zmq::socket_type::dealer;
            options.sends = true;
            options.linger = kEngineLinger;
            options.maximum_message_size = kMaximumControlMessageSize;
            options.maximum_parts = 1;
            break;
        case EngineSocket::kGuiData:
            options.high_water_mark = kEngineDataHighWaterMark;
            options.maximum_parts = kMaximumEngineMessageParts;
            break;
        case EngineSocket::kEngineData:
            options.type = zmq::socket_type::push;
            options.sends = true;
            options.linger = kEngineLinger;
            options.high_water_mark = kEngineDataHighWaterMark;
            options.maximum_parts = kMaximumEngineMessageParts;
            break;
    }
    return options;
}

class ZmqMessageSocket : public MessageSocket {
   public:
    ZmqMessageSocket(zmq::context_t& context, const SocketOptions& options) : sends_(options.sends), maximum_parts_(options.maximum_parts), socket_(context, options.type) {
        socket_.set(zmq::sockopt::linger, static_cast<int>(options.linger.count()));
        socket_.set(zmq::sockopt::maxmsgsize, options.maximum_message_size);
        if (options.conflate) {
            socket_.set(zmq::sockopt::conflate, 1);
        }
        if (options.high_water_mark) {
            socket_.set(zmq::sockopt::sndhwm, *options.high_water_mark);
            socket_.set(zmq::sockopt::rcvhwm, *options.high_water_mark);
        }
        if (options.router_mandatory) {
            socket_.set(zmq::sockopt::router_mandatory, 1);
        }
    }

    void Connect(const std::string& endpoint) override {
        try {
            socket_.connect(endpoint);
        } catch (const zmq::error_t& error) {
            throw SocketError("Cannot connect to \"" + endpoint + "\": " + error.what());
        }
    }

    void Bind(const std::string& endpoint) override {
        try {
            socket_.bind(endpoint);
        } catch (const zmq::error_t& error) {
            throw SocketError("Cannot bind to \"" + endpoint + "\": " + error.what());
        }
    }

    [[nodiscard]] std::string LastEndpoint() const override {
        try {
            return socket_.get(zmq::sockopt::last_endpoint);
        } catch (const zmq::error_t&) {
            return {};
        }
    }

    bool Send(const std::string_view message) override {
        if (!sends_) {
            return false;
        }
        try {
            return socket_.send(zmq::buffer(message.data(), message.size()), zmq::send_flags::dontwait).has_value();
        } catch (const zmq::error_t&) {
            // E.g. a request while the reply to the previous one is outstanding (EFSM).
            return false;
        }
    }

    std::optional<std::string> Receive(const std::chrono::milliseconds timeout) override {
        auto parts = ReceiveParts(timeout);
        if (!parts) {
            return std::nullopt;
        }
        // Single-part messages are the wire format of the TCP input; further parts are dropped.
        return std::move(parts->front());
    }

    bool SendParts(const std::vector<std::string_view>& parts, const std::chrono::milliseconds timeout) override {
        if (!sends_ || parts.empty()) {
            return false;
        }
        try {
            if (!WaitFor(ZMQ_POLLOUT, timeout)) {
                return false;
            }
            for (std::size_t index = 0; index < parts.size(); ++index) {
                // The C API, because cppzmq's combined send_flags are no valid enumerator.
                const int flags = index + 1 < parts.size() ? ZMQ_SNDMORE | ZMQ_DONTWAIT : ZMQ_DONTWAIT;
                if (zmq_send(socket_.handle(), parts[index].data(), parts[index].size(), flags) >= 0) {
                    continue;
                }
                const int error = zmq_errno();
                // Once the first part is queued, ZeroMQ accepts the remaining parts of the message as well. A ROUTER
                // socket fails on the first part (the routing ID) for a peer that is not, or no longer, connected.
                if (index == 0 && (error == EAGAIN || error == EINTR || error == EHOSTUNREACH)) {
                    return false;
                }
                throw SocketError("Sending part " + std::to_string(index + 1) + " of a message failed: " + zmq_strerror(error));
            }
            return true;
        } catch (const zmq::error_t& error) {
            if (error.num() == EINTR) {
                return false;
            }
            throw SocketError(std::string("Sending failed: ") + error.what());
        }
    }

    std::optional<std::vector<std::string>> ReceiveParts(const std::chrono::milliseconds timeout) override {
        try {
            if (!WaitFor(ZMQ_POLLIN, timeout)) {
                return std::nullopt;
            }
            std::vector<std::string> parts;
            zmq::message_t message;
            if (!socket_.recv(message, zmq::recv_flags::dontwait)) {
                return std::nullopt;
            }
            parts.push_back(message.to_string());
            // The remaining parts of a multi-part message are available at once (atomic delivery).
            bool too_long = false;
            while (message.more()) {
                if (!socket_.recv(message, zmq::recv_flags::none)) {
                    throw SocketError("Receiving failed: a message ended early.");
                }
                // The rest of a message that is too long is read and dropped, without keeping it.
                too_long = too_long || (maximum_parts_ && parts.size() >= *maximum_parts_);
                if (!too_long) {
                    parts.push_back(message.to_string());
                }
            }
            if (too_long) {
                return std::nullopt;
            }
            return parts;
        } catch (const zmq::error_t& error) {
            // A signal interrupted the wait; the caller simply waits again.
            if (error.num() == EINTR) {
                return std::nullopt;
            }
            throw SocketError(std::string("Receiving failed: ") + error.what());
        }
    }

   private:
    // Waits until the socket can receive (ZMQ_POLLIN) or send (ZMQ_POLLOUT); false on timeout.
    bool WaitFor(const short events, const std::chrono::milliseconds timeout) {
        std::array<zmq::pollitem_t, 1> items {zmq::pollitem_t {socket_.handle(), 0, events, 0}};
        return zmq::poll(items.data(), items.size(), timeout) != 0;
    }

    bool sends_;
    std::optional<std::size_t> maximum_parts_;
    zmq::socket_t socket_;
};

class ZmqSocketFactory : public SocketFactory {
   public:
    std::unique_ptr<MessageSocket> Create(const MessagePattern pattern) override { return CreateSocket(OptionsOf(pattern)); }

    std::unique_ptr<MessageSocket> CreateEngineSocket(const EngineSocket socket) override { return CreateSocket(OptionsOf(socket)); }

   private:
    std::unique_ptr<MessageSocket> CreateSocket(const SocketOptions& options) {
        try {
            return std::make_unique<ZmqMessageSocket>(context_, options);
        } catch (const zmq::error_t& error) {
            throw SocketError(std::string("Cannot create a ZeroMQ socket: ") + error.what());
        }
    }

    zmq::context_t context_;
};

}  // namespace

std::unique_ptr<SocketFactory> CreateZmqSocketFactory() {
    try {
        return std::make_unique<ZmqSocketFactory>();
    } catch (const zmq::error_t& error) {
        throw SocketError(std::string("Cannot create a ZeroMQ context: ") + error.what());
    }
}

}  // namespace vecosim::net
