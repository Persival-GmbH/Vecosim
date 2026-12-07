// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "net/message_socket.h"
#include "net/zmq_test_sender.h"

namespace vecosim::net {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kTimeout = 5000ms;

class ZmqMessageSocketTest : public ::testing::TestWithParam<MessagePattern> {
   protected:
    std::unique_ptr<SocketFactory> factory_ = CreateZmqSocketFactory();
};

TEST_P(ZmqMessageSocketTest, ConnectsAsynchronouslyToAnyValidEndpoint) {
    const test::ZmqTestSender sender(GetParam() == MessagePattern::kPushPull ? zmq::socket_type::push : zmq::socket_type::rep);

    for (const std::string& endpoint : {sender.Endpoint(), std::string("tcp://127.0.1.1:3459"), std::string("tcp://localhost:3459")}) {
        const auto socket = factory_->Create(GetParam());
        EXPECT_NO_THROW(socket->Connect(endpoint)) << endpoint;
    }
}

TEST_P(ZmqMessageSocketTest, RejectsInvalidEndpoints) {
    for (const std::string endpoint : {":3456", "", "tcp://127.0.1.1:"}) {
        const auto socket = factory_->Create(GetParam());
        EXPECT_THROW(socket->Connect(endpoint), SocketError) << endpoint;
    }
}

TEST_P(ZmqMessageSocketTest, ReturnsNothingWithoutSender) {
    const auto socket = factory_->Create(GetParam());
    socket->Connect("tcp://127.0.0.1:3459");

    EXPECT_FALSE(socket->Receive(10ms));
}

INSTANTIATE_TEST_SUITE_P(Patterns, ZmqMessageSocketTest, ::testing::Values(MessagePattern::kPushPull, MessagePattern::kClientServer));

TEST(ZmqPullSocketTest, ReceivesMessagesUnchanged) {
    test::ZmqTestSender sender(zmq::socket_type::push);
    const auto factory = CreateZmqSocketFactory();
    const auto socket = factory->Create(MessagePattern::kPushPull);
    socket->Connect(sender.Endpoint());

    const std::string corrupted("1234567890-=@#$%^&*()_+\0", 24);
    for (const std::string& sent : {std::string("first"), std::string(), corrupted}) {
        sender.Send(sent);
        EXPECT_EQ(socket->Receive(kTimeout), sent);
    }
}

TEST(ZmqPullSocketTest, DoesNotSend) {
    const auto factory = CreateZmqSocketFactory();
    const auto socket = factory->Create(MessagePattern::kPushPull);
    socket->Connect("tcp://127.0.0.1:3459");

    EXPECT_FALSE(socket->Send("ready"));
}

TEST(ZmqPullSocketTest, KeepsOnlyTheNewestMessage) {
    test::ZmqTestSender sender(zmq::socket_type::push);
    const auto factory = CreateZmqSocketFactory();
    const auto socket = factory->Create(MessagePattern::kPushPull);
    socket->Connect(sender.Endpoint());

    for (const char* message : {"1", "2", "3"}) {
        sender.Send(message);
    }
    // Lets all messages arrive before the first one is read.
    std::this_thread::sleep_for(500ms);

    EXPECT_EQ(socket->Receive(kTimeout), "3");
    EXPECT_FALSE(socket->Receive(50ms));
}

TEST(ZmqRequestSocketTest, RequestsAndReceivesOneReply) {
    test::ZmqTestSender sender(zmq::socket_type::rep);
    const auto factory = CreateZmqSocketFactory();
    const auto socket = factory->Create(MessagePattern::kClientServer);
    socket->Connect(sender.Endpoint());

    ASSERT_TRUE(socket->Send(kReadyRequest));
    EXPECT_EQ(sender.Receive(kTimeout), "ready");
    sender.Send("reply");

    EXPECT_EQ(socket->Receive(kTimeout), "reply");
    EXPECT_FALSE(socket->Receive(10ms));
}

TEST(ZmqRequestSocketTest, CannotRequestAgainBeforeTheReply) {
    const test::ZmqTestSender sender(zmq::socket_type::rep);
    const auto factory = CreateZmqSocketFactory();
    const auto socket = factory->Create(MessagePattern::kClientServer);
    socket->Connect(sender.Endpoint());

    EXPECT_TRUE(socket->Send(kReadyRequest));
    EXPECT_FALSE(socket->Send(kReadyRequest));
}

// The engine link: the GUI binds on a random local port, the engine connects.
class EngineSocketTest : public ::testing::Test {
   protected:
    // Binds a GUI socket and connects the matching engine socket to it.
    std::unique_ptr<MessageSocket> BindGui(const EngineSocket socket) {
        auto gui = factory_->CreateEngineSocket(socket);
        gui->Bind("tcp://127.0.0.1:*");
        return gui;
    }

    std::unique_ptr<MessageSocket> ConnectEngine(const EngineSocket socket, const MessageSocket& gui) {
        auto engine = factory_->CreateEngineSocket(socket);
        engine->Connect(gui.LastEndpoint());
        return engine;
    }

    std::unique_ptr<SocketFactory> factory_ = CreateZmqSocketFactory();
};

TEST_F(EngineSocketTest, BindsToAFreePortAndReportsIt) {
    const auto socket = factory_->CreateEngineSocket(EngineSocket::kGuiData);
    EXPECT_EQ(socket->LastEndpoint(), "");

    socket->Bind("tcp://127.0.0.1:*");

    std::smatch match;
    const std::string endpoint = socket->LastEndpoint();
    ASSERT_TRUE(std::regex_match(endpoint, match, std::regex(R"(tcp://127\.0\.0\.1:(\d+))"))) << endpoint;
    EXPECT_GT(std::stoi(match[1]), 0);
}

TEST_F(EngineSocketTest, RejectsEndpointsThatCannotBeBound) {
    const auto first = BindGui(EngineSocket::kGuiControl);
    const auto second = factory_->CreateEngineSocket(EngineSocket::kGuiControl);

    EXPECT_THROW(second->Bind(first->LastEndpoint()), SocketError);
    EXPECT_THROW(second->Bind("tcp://127.0.0.1:"), SocketError);
}

// Control messages go both ways at any time.
TEST_F(EngineSocketTest, ControlMessagesGoBothWays) {
    const auto gui = BindGui(EngineSocket::kGuiControl);
    const auto engine = ConnectEngine(EngineSocket::kEngineControl, *gui);

    // The GUI's ROUTER socket receives the engine's routing ID with every message and answers to it.
    ASSERT_TRUE(engine->Send("hello"));
    ASSERT_TRUE(engine->Send("loaded"));
    const auto hello = gui->ReceiveParts(kTimeout);
    ASSERT_TRUE(hello);
    ASSERT_EQ(hello->size(), 2U);
    EXPECT_EQ(hello->at(1), "hello");
    const std::string engine_id = hello->at(0);
    ASSERT_TRUE(gui->SendParts({engine_id, "run"}, kTimeout));

    EXPECT_EQ(gui->ReceiveParts(kTimeout), (std::vector<std::string> {engine_id, "loaded"}));
    EXPECT_EQ(engine->Receive(kTimeout), "run");
    EXPECT_FALSE(gui->ReceiveParts(10ms));
}

// The GUI answers only the peer it chose; a stray local peer on the same port never receives its commands.
TEST_F(EngineSocketTest, TheGuiControlSocketSendsOnlyToTheChosenPeer) {
    const auto gui = BindGui(EngineSocket::kGuiControl);
    const auto engine = ConnectEngine(EngineSocket::kEngineControl, *gui);
    const auto stray = ConnectEngine(EngineSocket::kEngineControl, *gui);
    ASSERT_TRUE(stray->Send("stray"));
    ASSERT_TRUE(engine->Send("hello"));
    std::string engine_id;
    std::string stray_id;
    for (int message = 0; message < 2; ++message) {
        const auto parts = gui->ReceiveParts(kTimeout);
        ASSERT_TRUE(parts);
        (parts->at(1) == "hello" ? engine_id : stray_id) = parts->at(0);
    }
    ASSERT_NE(engine_id, stray_id);

    for (int command = 0; command < 4; ++command) {
        ASSERT_TRUE(gui->SendParts({engine_id, "command " + std::to_string(command)}, kTimeout));
    }

    for (int command = 0; command < 4; ++command) {
        EXPECT_EQ(engine->Receive(kTimeout), "command " + std::to_string(command));
    }
    EXPECT_FALSE(stray->Receive(100ms));
}

TEST_F(EngineSocketTest, SendingToAnUnknownPeerFails) {
    const auto gui = BindGui(EngineSocket::kGuiControl);

    EXPECT_FALSE(gui->SendParts({"no such peer", "run"}, 10ms));
}

// A stray peer cannot make the GUI collect messages with many parts.
TEST_F(EngineSocketTest, MessagesWithTooManyPartsAreDropped) {
    const auto gui = BindGui(EngineSocket::kGuiData);
    const auto engine = ConnectEngine(EngineSocket::kEngineData, *gui);

    ASSERT_TRUE(engine->SendParts({"1", "2", "3"}, kTimeout));
    ASSERT_TRUE(engine->SendParts({"header", "osi"}, kTimeout));

    EXPECT_FALSE(gui->ReceiveParts(kTimeout));
    EXPECT_EQ(gui->ReceiveParts(kTimeout), (std::vector<std::string> {"header", "osi"}));
}

TEST_F(EngineSocketTest, MultiPartMessagesArriveCompleteAndInOrder) {
    const auto gui = BindGui(EngineSocket::kGuiData);
    const auto engine = ConnectEngine(EngineSocket::kEngineData, *gui);
    const std::string binary("osi\0bytes", 9);

    ASSERT_TRUE(engine->SendParts({"header 1", binary}, kTimeout));
    ASSERT_TRUE(engine->SendParts({"tick end"}, kTimeout));
    ASSERT_TRUE(engine->SendParts({"header 2", ""}, kTimeout));

    EXPECT_EQ(gui->ReceiveParts(kTimeout), (std::vector<std::string> {"header 1", binary}));
    EXPECT_EQ(gui->ReceiveParts(kTimeout), (std::vector<std::string> {"tick end"}));
    EXPECT_EQ(gui->ReceiveParts(kTimeout), (std::vector<std::string> {"header 2", ""}));
    EXPECT_FALSE(gui->ReceiveParts(10ms));
}

TEST_F(EngineSocketTest, TheGuiDataSocketDoesNotSend) {
    const auto gui = BindGui(EngineSocket::kGuiData);

    EXPECT_FALSE(gui->Send("x"));
    EXPECT_FALSE(gui->SendParts({"x"}, 10ms));
}

// When the receiver is behind, the sender waits instead of dropping messages.
TEST_F(EngineSocketTest, TheSenderWaitsAtTheHighWaterMark) {
    const auto gui = BindGui(EngineSocket::kGuiData);
    const auto engine = ConnectEngine(EngineSocket::kEngineData, *gui);
    const std::string payload(std::size_t {256} << 10, 'x');
    constexpr std::size_t kLimit = 100;

    std::size_t sent = 0;
    while (sent < kLimit && engine->SendParts({std::to_string(sent), payload}, 200ms)) {
        ++sent;
    }

    // A few messages fit into the queues and the TCP buffers; then sending times out.
    EXPECT_GE(sent, static_cast<std::size_t>(kEngineDataHighWaterMark));
    EXPECT_LT(sent, kLimit);
    for (std::size_t index = 0; index < sent; ++index) {
        const auto parts = gui->ReceiveParts(kTimeout);
        ASSERT_TRUE(parts);
        EXPECT_EQ(parts->at(0), std::to_string(index));
    }
    EXPECT_FALSE(gui->ReceiveParts(100ms));
}

// Every message of a fast sender reaches a slow receiver, in order.
TEST_F(EngineSocketTest, ASlowReceiverGetsEveryMessageInOrder) {
    const auto gui = BindGui(EngineSocket::kGuiData);
    const auto engine = ConnectEngine(EngineSocket::kEngineData, *gui);
    static constexpr std::size_t kMessages = 1000;  // static: MSVC does not let a lambda use a local constant without capturing it
    std::vector<std::string> received;
    std::thread receiver([&gui, &received] {
        while (received.size() < kMessages) {
            const auto parts = gui->ReceiveParts(kTimeout);
            if (!parts) {
                return;
            }
            received.push_back(parts->at(0) + "/" + parts->at(1));
            if (received.size() % 50 == 0) {
                std::this_thread::sleep_for(5ms);
            }
        }
    });

    bool all_sent = true;
    for (std::size_t index = 0; index < kMessages && all_sent; ++index) {
        all_sent = engine->SendParts({std::to_string(index), std::string(1000, 'x')}, kTimeout);
    }
    receiver.join();

    EXPECT_TRUE(all_sent);
    ASSERT_EQ(received.size(), kMessages);
    for (std::size_t index = 0; index < kMessages; ++index) {
        EXPECT_EQ(received[index], std::to_string(index) + "/" + std::string(1000, 'x'));
    }
}

}  // namespace
}  // namespace vecosim::net
