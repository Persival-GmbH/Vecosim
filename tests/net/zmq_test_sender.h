// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_NET_ZMQ_TEST_SENDER_H_
#define VECOSIM_TESTS_NET_ZMQ_TEST_SENDER_H_

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include <zmq.hpp>

namespace vecosim::test {

/**
 * @brief The sender side of a TCP input in tests: a bound ZMQ_PUSH or ZMQ_REP socket.
 *
 * By default it binds to a free port chosen by the operating system, so tests can run in parallel.
 */
class ZmqTestSender {
   public:
    /**
     * @brief Creates and binds the socket.
     * @param type zmq::socket_type::push or zmq::socket_type::rep.
     * @param endpoint Endpoint to bind; the default picks a free port on 127.0.0.1.
     */
    explicit ZmqTestSender(const zmq::socket_type type, const std::string& endpoint = "tcp://127.0.0.1:*") : socket_(context_, type) {
        socket_.set(zmq::sockopt::linger, 0);
        // A missing receiver fails the test instead of blocking it.
        socket_.set(zmq::sockopt::sndtimeo, kSendTimeoutMilliseconds);
        socket_.bind(endpoint);
        endpoint_ = socket_.get(zmq::sockopt::last_endpoint);
    }

    /// @return The bound endpoint, e.g. "tcp://127.0.0.1:41234".
    [[nodiscard]] const std::string& Endpoint() const { return endpoint_; }

    /// @return The bound port.
    [[nodiscard]] std::uint16_t Port() const { return static_cast<std::uint16_t>(std::stoi(endpoint_.substr(endpoint_.rfind(':') + 1))); }

    /**
     * @brief Sends a message, waiting until a peer can take it.
     * @param message The message.
     * @throws std::runtime_error if no peer takes it within 5 s.
     */
    void Send(const std::string_view message) {
        if (!socket_.send(zmq::buffer(message.data(), message.size()), zmq::send_flags::none)) {
            throw std::runtime_error("No receiver took the message.");
        }
    }

    /**
     * @brief Waits for a message (a request in client/server mode).
     * @param timeout Maximum waiting time.
     * @return The message, or no value after the timeout.
     */
    std::optional<std::string> Receive(const std::chrono::milliseconds timeout) {
        std::array<zmq::pollitem_t, 1> items {zmq::pollitem_t {socket_.handle(), 0, ZMQ_POLLIN, 0}};
        if (zmq::poll(items.data(), items.size(), timeout) == 0) {
            return std::nullopt;
        }
        zmq::message_t message;
        if (!socket_.recv(message, zmq::recv_flags::dontwait)) {
            return std::nullopt;
        }
        return message.to_string();
    }

   private:
    static constexpr int kSendTimeoutMilliseconds = 5000;

    zmq::context_t context_;
    zmq::socket_t socket_;
    std::string endpoint_;
};

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_NET_ZMQ_TEST_SENDER_H_
