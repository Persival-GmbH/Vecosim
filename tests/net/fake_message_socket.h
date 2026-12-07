// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_NET_FAKE_MESSAGE_SOCKET_H_
#define VECOSIM_TESTS_NET_FAKE_MESSAGE_SOCKET_H_

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/message_socket.h"

namespace vecosim::test {

/**
 * @brief The network as seen by fake sockets: messages queued by the test and requests sent by the receiver.
 *
 * Shared by the test and all sockets of a FakeSocketFactory; thread-safe.
 */
class FakeNetwork {
   public:
    /**
     * @brief Queues a message for the receiver.
     * @param message The message.
     */
    void Deliver(std::string message) {
        {
            const std::lock_guard lock(mutex_);
            inbox_.push_back(std::move(message));
        }
        changed_.notify_all();
    }

    /// @brief Lets Connect() of all following sockets fail.
    void FailConnect() {
        const std::lock_guard lock(mutex_);
        fail_connect_ = true;
    }

    /// @brief Lets Receive() of all following calls fail.
    void FailReceive() {
        const std::lock_guard lock(mutex_);
        fail_receive_ = true;
    }

    /// @return Messages sent by the receiver.
    [[nodiscard]] std::vector<std::string> Sent() const {
        const std::lock_guard lock(mutex_);
        return sent_;
    }

    /// @return Number of sockets created.
    [[nodiscard]] int SocketsCreated() const {
        const std::lock_guard lock(mutex_);
        return sockets_created_;
    }

    /// @return Number of queued messages not yet received.
    [[nodiscard]] std::size_t Pending() const {
        const std::lock_guard lock(mutex_);
        return inbox_.size();
    }

    /// @cond Used by the fake sockets
    void OnCreate() {
        const std::lock_guard lock(mutex_);
        ++sockets_created_;
    }

    void Connect(const std::string& endpoint) {
        const std::lock_guard lock(mutex_);
        if (fail_connect_) {
            throw net::SocketError("Cannot connect to \"" + endpoint + "\"");
        }
    }

    void Send(const std::string_view message) {
        const std::lock_guard lock(mutex_);
        sent_.emplace_back(message);
    }

    std::optional<std::string> Receive(const std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        if (fail_receive_) {
            throw net::SocketError("Receiving failed");
        }
        if (!changed_.wait_for(lock, timeout, [this] { return !inbox_.empty(); })) {
            return std::nullopt;
        }
        std::string message = std::move(inbox_.front());
        inbox_.pop_front();
        return message;
    }

    /// @endcond

   private:
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::string> inbox_;
    std::vector<std::string> sent_;
    int sockets_created_ = 0;
    bool fail_connect_ = false;
    bool fail_receive_ = false;
};

/**
 * @brief A message socket on a FakeNetwork; push/pull sockets do not send, like the real ones. Multi-part messages
 * are sent and received as single parts.
 */
class FakeMessageSocket : public net::MessageSocket {
   public:
    FakeMessageSocket(std::shared_ptr<FakeNetwork> network, const bool sends) : network_(std::move(network)), sends_(sends) {}

    void Connect(const std::string& endpoint) override { network_->Connect(endpoint); }

    void Bind(const std::string& endpoint) override { last_endpoint_ = endpoint; }

    [[nodiscard]] std::string LastEndpoint() const override { return last_endpoint_; }

    bool Send(const std::string_view message) override {
        if (!sends_) {
            return false;
        }
        network_->Send(message);
        return true;
    }

    std::optional<std::string> Receive(const std::chrono::milliseconds timeout) override { return network_->Receive(timeout); }

    bool SendParts(const std::vector<std::string_view>& parts, const std::chrono::milliseconds /*timeout*/) override {
        if (!sends_) {
            return false;
        }
        for (const std::string_view part : parts) {
            network_->Send(part);
        }
        return true;
    }

    std::optional<std::vector<std::string>> ReceiveParts(const std::chrono::milliseconds timeout) override {
        auto message = network_->Receive(timeout);
        if (!message) {
            return std::nullopt;
        }
        return std::vector<std::string> {std::move(*message)};
    }

   private:
    std::shared_ptr<FakeNetwork> network_;
    bool sends_;
    std::string last_endpoint_;
};

/**
 * @brief Creates FakeMessageSocket instances on one FakeNetwork.
 */
class FakeSocketFactory : public net::SocketFactory {
   public:
    /// @param network The network of all created sockets.
    explicit FakeSocketFactory(std::shared_ptr<FakeNetwork> network) : network_(std::move(network)) {}

    std::unique_ptr<net::MessageSocket> Create(const net::MessagePattern pattern) override {
        network_->OnCreate();
        return std::make_unique<FakeMessageSocket>(network_, pattern == net::MessagePattern::kClientServer);
    }

    std::unique_ptr<net::MessageSocket> CreateEngineSocket(const net::EngineSocket socket) override {
        network_->OnCreate();
        return std::make_unique<FakeMessageSocket>(network_, socket != net::EngineSocket::kGuiData);
    }

   private:
    std::shared_ptr<FakeNetwork> network_;
};

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_NET_FAKE_MESSAGE_SOCKET_H_
