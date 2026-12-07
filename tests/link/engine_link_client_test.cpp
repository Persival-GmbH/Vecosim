// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The GUI's control channel on its own thread on real ZeroMQ sockets.

#include "link/engine_link_client.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "link/engine_link.h"
#include "version.h"

namespace vecosim::link {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kTimeout = 5000ms;

proto::ControlMessage Hello(const SessionToken& token) {
    proto::ControlMessage message;
    message.mutable_hello()->set_token(token.Bytes());
    message.mutable_hello()->set_protocol_version(kProtocolVersion);
    message.mutable_hello()->set_vecosim_version(kVersion);
    return message;
}

class EngineLinkClientTest : public ::testing::Test {
   protected:
    EngineLinkClientTest() : client_(*factory_, token_, "vecosim-cli", [this] { ++notifications_; }) {
        engine_ = factory_->CreateEngineSocket(net::EngineSocket::kEngineControl);
        engine_->Connect(client_.Endpoint());
    }

    // Waits until receipts arrived and takes them.
    std::vector<ControlReceipt> WaitForReceipts(const std::size_t count) {
        std::vector<ControlReceipt> receipts;
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (receipts.size() < count && std::chrono::steady_clock::now() < deadline) {
            for (auto& receipt : client_.TakeReceipts()) {
                receipts.push_back(std::move(receipt));
            }
            std::this_thread::sleep_for(5ms);
        }
        return receipts;
    }

    std::unique_ptr<net::SocketFactory> factory_ = net::CreateZmqSocketFactory();
    SessionToken token_ = SessionToken::Random();
    std::atomic<int> notifications_ {0};
    EngineLinkClient client_;
    std::unique_ptr<net::MessageSocket> engine_;
};

TEST_F(EngineLinkClientTest, ReceivesTheEnginesMessagesAndNotifies) {
    ASSERT_TRUE(engine_->Send(Encode(Hello(token_))));

    const auto receipts = WaitForReceipts(1);

    ASSERT_EQ(receipts.size(), 1U);
    ASSERT_TRUE(receipts[0].message);
    EXPECT_TRUE(receipts[0].message->has_hello());
    EXPECT_FALSE(receipts[0].problem);
    EXPECT_GE(notifications_.load(), 1);
}

TEST_F(EngineLinkClientTest, SendsCommandsQueuedBeforeTheHelloOnceTheEngineIsKnown) {
    proto::ControlMessage load;
    load.mutable_load();
    client_.Send(load);
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(engine_->Receive(0ms)) << "nothing is sent to an unknown peer";

    ASSERT_TRUE(engine_->Send(Encode(Hello(token_))));

    const auto bytes = engine_->Receive(kTimeout);
    ASSERT_TRUE(bytes);
    const auto message = DecodeControlMessage(*bytes);
    ASSERT_TRUE(message);
    EXPECT_TRUE(message->has_load());
}

TEST_F(EngineLinkClientTest, ReportsAStrayPeerAsAProblem) {
    ASSERT_TRUE(engine_->Send(Encode(Hello(SessionToken::Random()))));

    const auto receipts = WaitForReceipts(1);

    ASSERT_EQ(receipts.size(), 1U);
    EXPECT_FALSE(receipts[0].message);
    ASSERT_TRUE(receipts[0].problem);
    EXPECT_EQ(receipts[0].problem->severity, report::Severity::kWarning);
}

TEST_F(EngineLinkClientTest, CountsEmptyPolls) {
    const std::uint64_t before = client_.EmptyPolls();
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while (client_.EmptyPolls() < before + 2 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(5ms);
    }

    EXPECT_GE(client_.EmptyPolls(), before + 2);
}

}  // namespace
}  // namespace vecosim::link
