// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The GUI's end of the control channel on real ZeroMQ sockets: it talks to the engine that sent the
// right token only, and ignores stray local peers.

#include "link/gui_control_channel.h"

#include <chrono>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "link/engine_link.h"
#include "version.h"

namespace vecosim::link {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kTimeout = 5000ms;

proto::ControlMessage Hello(const SessionToken& token, const std::uint32_t version = kProtocolVersion) {
    proto::ControlMessage message;
    message.mutable_hello()->set_token(token.Bytes());
    message.mutable_hello()->set_protocol_version(version);
    message.mutable_hello()->set_vecosim_version(kVersion);
    return message;
}

proto::ControlMessage Progress(const std::uint64_t ticks) {
    proto::ControlMessage message;
    message.mutable_progress()->set_ticks(ticks);
    return message;
}

class GuiControlChannelTest : public ::testing::Test {
   protected:
    // A peer that connects to the GUI like an engine.
    std::unique_ptr<net::MessageSocket> Peer() {
        auto socket = factory_->CreateEngineSocket(net::EngineSocket::kEngineControl);
        socket->Connect(channel_.Endpoint());
        return socket;
    }

    // Receives until a receipt with content arrives.
    ControlReceipt Next() {
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (std::chrono::steady_clock::now() < deadline) {
            ControlReceipt receipt = channel_.Receive(50ms);
            if (receipt.message || receipt.problem) {
                return receipt;
            }
        }
        ADD_FAILURE() << "nothing received";
        return {};
    }

    std::unique_ptr<net::SocketFactory> factory_ = net::CreateZmqSocketFactory();
    SessionToken token_ = SessionToken::Random();
    GuiControlChannel channel_ {*factory_, token_, "/opt/vecosim/vecosim-cli"};
};

TEST_F(GuiControlChannelTest, BindsALocalPort) { EXPECT_EQ(channel_.Endpoint().rfind("tcp://127.0.0.1:", 0), 0U) << channel_.Endpoint(); }

TEST_F(GuiControlChannelTest, TalksToTheEngineAfterItsHello) {
    const auto engine = Peer();
    EXPECT_FALSE(channel_.Send(Progress(1), 10ms)) << "no engine yet";

    ASSERT_TRUE(engine->Send(Encode(Hello(token_))));
    const ControlReceipt hello = Next();
    ASSERT_TRUE(hello.message);
    EXPECT_TRUE(hello.message->has_hello());
    EXPECT_FALSE(hello.problem);
    EXPECT_TRUE(channel_.HasEngine());

    ASSERT_TRUE(engine->Send(Encode(Progress(3))));
    EXPECT_EQ(Next().message->progress().ticks(), 3U);
    proto::ControlMessage run;
    run.mutable_run();
    ASSERT_TRUE(channel_.Send(run, kTimeout));
    const auto received = engine->Receive(kTimeout);
    ASSERT_TRUE(received);
    EXPECT_TRUE(DecodeControlMessage(*received)->has_run());
}

TEST_F(GuiControlChannelTest, IgnoresStrayPeers) {
    // A local program that connects to the port: junk, a Hello with a wrong token, and messages after the engine's
    // Hello are ignored with a Warning; it never receives a command.
    const auto stray = Peer();
    const auto engine = Peer();
    ASSERT_TRUE(stray->Send("junk"));
    ControlReceipt junk = Next();
    EXPECT_FALSE(junk.message);
    ASSERT_TRUE(junk.problem);
    EXPECT_EQ(junk.problem->severity, report::Severity::kWarning);
    EXPECT_FALSE(junk.problem->hint.empty());
    ASSERT_TRUE(stray->Send(Encode(Hello(SessionToken::Random()))));
    EXPECT_TRUE(Next().problem);
    EXPECT_FALSE(channel_.HasEngine());

    ASSERT_TRUE(engine->Send(Encode(Hello(token_))));
    EXPECT_TRUE(Next().message);
    ASSERT_TRUE(stray->Send(Encode(Hello(token_))));
    const ControlReceipt late = Next();
    EXPECT_FALSE(late.message) << "a second Hello with the token, from another peer";
    EXPECT_TRUE(late.problem);

    proto::ControlMessage stop;
    stop.mutable_stop();
    for (int command = 0; command < 4; ++command) {
        ASSERT_TRUE(channel_.Send(stop, kTimeout));
    }
    for (int command = 0; command < 4; ++command) {
        EXPECT_TRUE(engine->Receive(kTimeout));
    }
    EXPECT_FALSE(stray->Receive(100ms));
}

TEST_F(GuiControlChannelTest, AnEngineOfAnotherVersionIsAnError) {
    const auto engine = Peer();
    ASSERT_TRUE(engine->Send(Encode(Hello(token_, kProtocolVersion + 1))));

    const ControlReceipt hello = Next();

    ASSERT_TRUE(hello.message);
    ASSERT_TRUE(hello.problem);
    EXPECT_EQ(hello.problem->severity, report::Severity::kError);
    EXPECT_NE(hello.problem->message.find("/opt/vecosim/vecosim-cli"), std::string::npos);
}

TEST_F(GuiControlChannelTest, AnUnreadableMessageOfTheEngineIsAnError) {
    const auto engine = Peer();
    ASSERT_TRUE(engine->Send(Encode(Hello(token_))));
    ASSERT_TRUE(Next().message);

    ASSERT_TRUE(engine->Send(std::string("\xff\xff\xff", 3)));
    const ControlReceipt receipt = Next();

    EXPECT_FALSE(receipt.message);
    ASSERT_TRUE(receipt.problem);
    EXPECT_EQ(receipt.problem->severity, report::Severity::kError);
}

}  // namespace
}  // namespace vecosim::link
