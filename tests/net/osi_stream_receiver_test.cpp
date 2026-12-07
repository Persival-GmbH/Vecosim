// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/osi_stream_receiver.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "net/fake_message_socket.h"
#include "net/zmq_test_sender.h"
#include "osi/osi_normalization.h"
#include "osi/osi_version_check.h"
#include "support/trace_file_writer.h"

namespace vecosim::net {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kWaitTimeout = 5000ms;
constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;
const std::string kGarbage("\xff\xff\xff\xff\x0f", 5);

// Polls until the condition holds or the timeout expires.
bool WaitUntil(const std::function<bool()>& condition, const std::chrono::milliseconds timeout = kWaitTimeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(2ms);
    }
    return true;
}

class RecordingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        const std::lock_guard lock(mutex_);
        reports_.push_back(report);
    }

    [[nodiscard]] int Count(const report::Severity severity) const {
        const std::lock_guard lock(mutex_);
        return static_cast<int>(std::count_if(reports_.cbegin(), reports_.cend(), [severity](const report::Report& report) { return report.severity == severity; }));
    }

    [[nodiscard]] std::vector<report::Report> Reports() const {
        const std::lock_guard lock(mutex_);
        return reports_;
    }

   private:
    mutable std::mutex mutex_;
    std::vector<report::Report> reports_;
};

// Records the notifications of a receiver.
class Notifications {
   public:
    ReceiverCallbacks Callbacks() {
        return ReceiverCallbacks {[this](const ReceiverState state) {
                                      const std::lock_guard lock(mutex_);
                                      states_.push_back(state);
                                  },
                                  [this] {
                                      const std::lock_guard lock(mutex_);
                                      ++frames_available_;
                                  }};
    }

    [[nodiscard]] std::vector<ReceiverState> States() const {
        const std::lock_guard lock(mutex_);
        return states_;
    }

    [[nodiscard]] std::optional<ReceiverState> State() const {
        const std::lock_guard lock(mutex_);
        return states_.empty() ? std::nullopt : std::optional(states_.back());
    }

    [[nodiscard]] int FramesAvailable() const {
        const std::lock_guard lock(mutex_);
        return frames_available_;
    }

   private:
    mutable std::mutex mutex_;
    std::vector<ReceiverState> states_;
    int frames_available_ = 0;
};

// A SensorData message of the built-in OSI version with a timestamp and one moving object.
std::string SensorData(const std::int64_t seconds, const std::uint64_t object_id) {
    osi3::SensorData sensor_data;
    const osi::OsiVersion version = osi::BuiltInOsiVersion();
    sensor_data.mutable_version()->set_version_major(version.major);
    sensor_data.mutable_version()->set_version_minor(version.minor);
    sensor_data.mutable_version()->set_version_patch(version.patch);
    sensor_data.MergeFromString(test::SerializedSensorData(seconds, object_id));
    return sensor_data.SerializeAsString();
}

std::string SensorDataWithVersion(const std::uint32_t minor) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_version()->set_version_major(3);
    sensor_data.mutable_version()->set_version_minor(minor);
    sensor_data.mutable_version()->set_version_patch(0);
    sensor_data.add_sensor_view()->mutable_global_ground_truth();
    return sensor_data.SerializeAsString();
}

std::uint64_t ObjectIdOf(const data::Frame& frame) { return osi::GroundTruthOf(*frame.data)->moving_object(0).id().value(); }

class OsiStreamReceiverTest : public ::testing::Test {
   protected:
    void SetUp() override { reporter_->AddSink(sink_); }

    std::unique_ptr<OsiStreamReceiver> Start(const MessagePattern pattern, const ReceiverTimings timings = {}) {
        TcpConnectionSettings settings;
        settings.pattern = pattern;
        return std::make_unique<OsiStreamReceiver>(settings, reporter_, std::make_unique<test::FakeSocketFactory>(network_), notifications_.Callbacks(), timings);
    }

    // Takes the next frame like a consumer that is done with it at once.
    static std::optional<data::Frame> WaitForFrame(OsiStreamReceiver& receiver) {
        std::optional<data::Frame> frame;
        WaitUntil([&] {
            frame = receiver.TakeFrame();
            return frame.has_value();
        });
        receiver.Acknowledge();
        return frame;
    }

    std::shared_ptr<report::Reporter> reporter_ = std::make_shared<report::Reporter>();
    std::shared_ptr<RecordingSink> sink_ = std::make_shared<RecordingSink>();
    std::shared_ptr<test::FakeNetwork> network_ = std::make_shared<test::FakeNetwork>();
    Notifications notifications_;
};

TEST_F(OsiStreamReceiverTest, NamesStates) {
    EXPECT_EQ(StatusText(ReceiverState::kConnecting, "tcp://127.0.0.1:3456"), "Initializing TCP socket tcp://127.0.0.1:3456");
    EXPECT_EQ(StatusText(ReceiverState::kWaiting, "tcp://127.0.0.1:3456"), "Waiting for first message from TCP socket tcp://127.0.0.1:3456");
    EXPECT_EQ(StatusText(ReceiverState::kReceiving, "tcp://127.0.0.1:3456"), "TCP connected to socket tcp://127.0.0.1:3456");
    EXPECT_NE(StatusText(ReceiverState::kNoData, "tcp://h:1").find("tcp://h:1"), std::string::npos);
    EXPECT_NE(StatusText(ReceiverState::kFailed, "tcp://h:1").find("failed"), std::string::npos);
}

TEST_F(OsiStreamReceiverTest, ReportsFailedConnection) {
    network_->FailConnect();

    const auto receiver = Start(MessagePattern::kPushPull);

    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kFailed; }));
    EXPECT_EQ(notifications_.States(), (std::vector {ReceiverState::kConnecting, ReceiverState::kFailed}));
    EXPECT_EQ(sink_->Count(report::Severity::kError), 1);
    EXPECT_EQ(sink_->Reports().at(0).source, "tcp://127.0.0.1:3456");
}

TEST_F(OsiStreamReceiverTest, ReportsFailedReceive) {
    network_->FailReceive();

    const auto receiver = Start(MessagePattern::kPushPull);

    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kFailed; }));
    EXPECT_EQ(sink_->Count(report::Severity::kError), 1);
}

TEST_F(OsiStreamReceiverTest, WaitsForTheFirstMessage) {
    const auto receiver = Start(MessagePattern::kPushPull);

    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kWaiting; }));
    EXPECT_FALSE(receiver->TakeFrame());
}

TEST_F(OsiStreamReceiverTest, DeliversFramesWithTimesRelativeToTheFirstMessage) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(SensorData(10, 1));

    const auto first = WaitForFrame(*receiver);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->index, 0U);
    EXPECT_EQ(first->time, 0);
    EXPECT_EQ(ObjectIdOf(*first), 1U);
    EXPECT_EQ(notifications_.State(), ReceiverState::kReceiving);
    EXPECT_EQ(notifications_.States(), (std::vector {ReceiverState::kConnecting, ReceiverState::kWaiting, ReceiverState::kReceiving}));

    network_->Deliver(SensorData(11, 2));
    const auto second = WaitForFrame(*receiver);
    ASSERT_TRUE(second);
    EXPECT_EQ(second->index, 1U);
    EXPECT_EQ(second->time, kNanosecondsPerSecond);
    EXPECT_EQ(ObjectIdOf(*second), 2U);
}

TEST_F(OsiStreamReceiverTest, RestartsTheTimeWhenTimestampsJumpBack) {
    const auto receiver = Start(MessagePattern::kPushPull);
    for (const std::int64_t seconds : {10, 12}) {
        network_->Deliver(SensorData(seconds, 1));
        ASSERT_TRUE(WaitForFrame(*receiver));
    }

    network_->Deliver(SensorData(5, 1));

    const auto restarted = WaitForFrame(*receiver);
    ASSERT_TRUE(restarted);
    EXPECT_EQ(restarted->time, 0);
    EXPECT_EQ(restarted->index, 2U);
}

TEST_F(OsiStreamReceiverTest, UsesTheReceiveTimeWithoutTimestamps) {
    osi3::SensorData without_timestamp;
    without_timestamp.add_sensor_view();
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(without_timestamp.SerializeAsString());
    const auto first = WaitForFrame(*receiver);
    ASSERT_TRUE(first);
    std::this_thread::sleep_for(20ms);

    network_->Deliver(without_timestamp.SerializeAsString());

    const auto second = WaitForFrame(*receiver);
    ASSERT_TRUE(second);
    EXPECT_EQ(first->time, 0);
    EXPECT_GE(second->time, 20'000'000);
}

TEST_F(OsiStreamReceiverTest, PushPullNeverSends) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(SensorData(1, 1));

    ASSERT_TRUE(WaitForFrame(*receiver));
    EXPECT_TRUE(network_->Sent().empty());
}

TEST_F(OsiStreamReceiverTest, FetchesTheNextMessageOnlyAfterTheFrameWasTaken) {
    const auto receiver = Start(MessagePattern::kPushPull);
    for (int index = 0; index < 3; ++index) {
        network_->Deliver(SensorData(index, static_cast<std::uint64_t>(index)));
    }

    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(network_->Pending(), 2U);
    EXPECT_EQ(notifications_.FramesAvailable(), 1);

    ASSERT_TRUE(receiver->TakeFrame());
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 2; }));
    EXPECT_EQ(network_->Pending(), 1U);
}

TEST_F(OsiStreamReceiverTest, ClientServerRequestsOneMessagePerTakenFrame) {
    const auto receiver = Start(MessagePattern::kClientServer);
    network_->Deliver(SensorData(1, 1));
    network_->Deliver(SensorData(2, 2));

    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(network_->Sent(), std::vector<std::string> {"ready"});

    ASSERT_TRUE(receiver->TakeFrame());
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(network_->Sent(), std::vector<std::string> {"ready"});

    receiver->Acknowledge();
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 2; }));
    EXPECT_EQ(network_->Sent(), (std::vector<std::string> {"ready", "ready"}));
}

TEST_F(OsiStreamReceiverTest, ClientServerDoesNotTimeOutWhileWaitingForTheAcknowledgement) {
    const auto receiver = Start(MessagePattern::kClientServer, ReceiverTimings {50ms, 5ms});
    network_->Deliver(SensorData(1, 1));
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));
    ASSERT_TRUE(receiver->TakeFrame());

    // Rendering takes much longer than the no-data timeout.
    std::this_thread::sleep_for(300ms);

    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 0);
    EXPECT_EQ(network_->SocketsCreated(), 1);
    EXPECT_EQ(network_->Sent().size(), 1U);
    EXPECT_EQ(notifications_.State(), ReceiverState::kReceiving);
    receiver->Acknowledge();
    ASSERT_TRUE(WaitUntil([&] { return network_->Sent().size() == 2; }));
}

TEST_F(OsiStreamReceiverTest, PushPullNeedsNoAcknowledgement) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(SensorData(1, 1));
    network_->Deliver(SensorData(2, 2));
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));

    ASSERT_TRUE(receiver->TakeFrame());

    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 2; }));
}

TEST_F(OsiStreamReceiverTest, ReportsUnreadableMessagesOnceAndContinues) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(kGarbage);
    network_->Deliver(kGarbage);
    network_->Deliver(SensorData(1, 7));

    const auto frame = WaitForFrame(*receiver);

    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->index, 0U);
    EXPECT_EQ(ObjectIdOf(*frame), 7U);
    EXPECT_EQ(sink_->Count(report::Severity::kError), 1);
    EXPECT_NE(sink_->Reports().at(0).message.find("SensorData"), std::string::npos);
}

TEST_F(OsiStreamReceiverTest, IgnoresEmptyMessagesWithAWarning) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver("");
    network_->Deliver(SensorData(1, 1));

    ASSERT_TRUE(WaitForFrame(*receiver));
    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 1);
    EXPECT_EQ(notifications_.FramesAvailable(), 1);
}

TEST_F(OsiStreamReceiverTest, ChecksTheOsiVersionOfTheFirstMessage) {
    const auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(SensorDataWithVersion(5));
    ASSERT_TRUE(WaitForFrame(*receiver));
    network_->Deliver(SensorDataWithVersion(4));
    ASSERT_TRUE(WaitForFrame(*receiver));

    const auto reports = sink_->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports.at(0).severity, report::Severity::kInfo);
    EXPECT_NE(reports.at(0).message.find("3.5.0"), std::string::npos);
}

TEST_F(OsiStreamReceiverTest, WarnsOnceWithoutDataAndInformsWhenDataResumes) {
    const auto receiver = Start(MessagePattern::kPushPull, ReceiverTimings {100ms, 5ms});

    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kNoData; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 1);
    EXPECT_EQ(network_->SocketsCreated(), 1);

    network_->Deliver(SensorData(1, 1));
    ASSERT_TRUE(WaitForFrame(*receiver));
    EXPECT_EQ(notifications_.State(), ReceiverState::kReceiving);
    EXPECT_EQ(sink_->Count(report::Severity::kInfo), 1);
}

TEST_F(OsiStreamReceiverTest, DoesNotWarnWhileTheConsumerHoldsTheFrame) {
    const auto receiver = Start(MessagePattern::kPushPull, ReceiverTimings {100ms, 5ms});
    network_->Deliver(SensorData(1, 1));
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));

    std::this_thread::sleep_for(300ms);

    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 0);
    EXPECT_EQ(notifications_.State(), ReceiverState::kReceiving);
}

TEST_F(OsiStreamReceiverTest, ClientServerReplacesTheSocketWithoutData) {
    const auto receiver = Start(MessagePattern::kClientServer, ReceiverTimings {50ms, 5ms});

    ASSERT_TRUE(WaitUntil([&] { return network_->SocketsCreated() >= 3; }));
    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 1);
    // Every new socket requests again.
    EXPECT_GE(network_->Sent().size(), 3U);
}

TEST_F(OsiStreamReceiverTest, StopsWhileWaitingForTheConsumer) {
    auto receiver = Start(MessagePattern::kPushPull);
    network_->Deliver(SensorData(1, 1));
    ASSERT_TRUE(WaitUntil([&] { return notifications_.FramesAvailable() == 1; }));

    receiver.reset();

    EXPECT_EQ(notifications_.FramesAvailable(), 1);
}

// End-to-end with real ZeroMQ sockets on a free local port.

TEST_F(OsiStreamReceiverTest, ReceivesFromAPushSender) {
    test::ZmqTestSender sender(zmq::socket_type::push);
    const TcpConnectionSettings settings {"127.0.0.1", sender.Port(), osi::OsiMessageType::kSensorData, MessagePattern::kPushPull};
    OsiStreamReceiver receiver(settings, reporter_, CreateZmqSocketFactory(), notifications_.Callbacks());

    sender.Send(SensorData(3, 42));

    const auto frame = WaitForFrame(receiver);
    ASSERT_TRUE(frame);
    EXPECT_EQ(ObjectIdOf(*frame), 42U);
}

TEST_F(OsiStreamReceiverTest, ReceivesEveryFrameFromAReplySender) {
    test::ZmqTestSender sender(zmq::socket_type::rep);
    const TcpConnectionSettings settings {"127.0.0.1", sender.Port(), osi::OsiMessageType::kSensorData, MessagePattern::kClientServer};
    OsiStreamReceiver receiver(settings, reporter_, CreateZmqSocketFactory(), notifications_.Callbacks());

    for (std::uint64_t index = 0; index < 3; ++index) {
        ASSERT_EQ(sender.Receive(kWaitTimeout), "ready");
        sender.Send(SensorData(static_cast<std::int64_t>(index), index));
        const auto frame = WaitForFrame(receiver);
        ASSERT_TRUE(frame);
        EXPECT_EQ(frame->index, index);
        EXPECT_EQ(ObjectIdOf(*frame), index);
    }
}

TEST_F(OsiStreamReceiverTest, ClientServerRecoversFromALostReply) {
    test::ZmqTestSender sender(zmq::socket_type::rep);
    const TcpConnectionSettings settings {"127.0.0.1", sender.Port(), osi::OsiMessageType::kSensorData, MessagePattern::kClientServer};
    OsiStreamReceiver receiver(settings, reporter_, CreateZmqSocketFactory(), notifications_.Callbacks(), ReceiverTimings {200ms, 10ms});
    ASSERT_EQ(sender.Receive(kWaitTimeout), "ready");
    sender.Send(SensorData(1, 1));
    ASSERT_TRUE(WaitForFrame(receiver));

    // The reply to the next request is lost: the receiver replaces its request socket after the timeout.
    ASSERT_EQ(sender.Receive(kWaitTimeout), "ready");
    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kNoData; }));
    sender.Send("lost");  // goes to the closed socket and is dropped

    ASSERT_EQ(sender.Receive(kWaitTimeout), "ready");
    sender.Send(SensorData(2, 2));
    const auto frame = WaitForFrame(receiver);
    ASSERT_TRUE(frame);
    EXPECT_EQ(ObjectIdOf(*frame), 2U);
    EXPECT_EQ(notifications_.State(), ReceiverState::kReceiving);
    EXPECT_EQ(sink_->Count(report::Severity::kError), 0);
}

TEST_F(OsiStreamReceiverTest, ClientServerRecoversAfterTheSenderRestarts) {
#ifdef _WIN32
    GTEST_SKIP() << "Windows may refuse to bind the port again while the closed connection is in TIME_WAIT.";
#endif
    auto sender = std::make_unique<test::ZmqTestSender>(zmq::socket_type::rep);
    const std::string endpoint = sender->Endpoint();
    const TcpConnectionSettings settings {"127.0.0.1", sender->Port(), osi::OsiMessageType::kSensorData, MessagePattern::kClientServer};
    OsiStreamReceiver receiver(settings, reporter_, CreateZmqSocketFactory(), notifications_.Callbacks(), ReceiverTimings {200ms, 10ms});
    ASSERT_EQ(sender->Receive(kWaitTimeout), "ready");
    sender->Send(SensorData(1, 1));
    ASSERT_TRUE(WaitForFrame(receiver));

    // The sender takes the next request and stops without replying, then starts again on the same port.
    ASSERT_EQ(sender->Receive(kWaitTimeout), "ready");
    sender.reset();
    ASSERT_TRUE(WaitUntil([&] { return notifications_.State() == ReceiverState::kNoData; }));
    sender = std::make_unique<test::ZmqTestSender>(zmq::socket_type::rep, endpoint);

    ASSERT_EQ(sender->Receive(kWaitTimeout), "ready");
    sender->Send(SensorData(2, 2));
    const auto frame = WaitForFrame(receiver);
    ASSERT_TRUE(frame);
    EXPECT_EQ(ObjectIdOf(*frame), 2U);
}

}  // namespace
}  // namespace vecosim::net
