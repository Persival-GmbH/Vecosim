// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The GUI's data channel on its own thread on real ZeroMQ sockets: complete ticks only, the newest
// message per input, and every unusable message dropped with a Warning.

#include "link/engine_stream_receiver.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "link/engine_link.h"
#include "net/osi_decoding.h"
#include "osi/osi_version_check.h"
#include "support/collecting_reporter.h"

namespace vecosim::link {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kTimeout = 5000ms;

proto::StreamInfo Stream(const std::uint32_t input, const std::string& node, const std::string& type) {
    proto::StreamInfo stream;
    stream.set_input(input);
    stream.set_producer_node(node);
    stream.set_producer_port("Out");
    stream.set_message_type(type);
    return stream;
}

// The built-in OSI version, so the version check adds no report.
void SetVersion(osi3::InterfaceVersion& version) {
    const osi::OsiVersion built_in = osi::BuiltInOsiVersion();
    version.set_version_major(built_in.major);
    version.set_version_minor(built_in.minor);
    version.set_version_patch(built_in.patch);
}

// A SensorView with a ground truth whose host vehicle has an id.
std::string SensorViewBytes(const std::uint64_t host) {
    osi3::SensorView view;
    SetVersion(*view.mutable_version());
    view.mutable_global_ground_truth()->mutable_host_vehicle_id()->set_value(host);
    return view.SerializeAsString();
}

// A SensorData that is not empty (an empty message has no bytes, which is a decoding error).
std::string SensorDataBytes() {
    osi3::SensorData data;
    SetVersion(*data.mutable_version());
    data.mutable_timestamp()->set_seconds(1);
    return data.SerializeAsString();
}

class EngineStreamReceiverTest : public ::testing::Test {
   protected:
    EngineStreamReceiverTest() {
        auto socket = factory_->CreateEngineSocket(net::EngineSocket::kGuiData);
        socket->Bind("tcp://127.0.0.1:*");
        receiver_ = std::make_unique<EngineStreamReceiver>(std::move(socket), token_, reporter_, [this] { ++notifications_; });
        receiver_->SetStreams({Stream(0, "source", "SensorView"), Stream(1, "sensor", "SensorData")});
        engine_ = factory_->CreateEngineSocket(net::EngineSocket::kEngineData);
        engine_->Connect(receiver_->Endpoint());
    }

    void SendFrame(const std::uint32_t input, const std::uint64_t tick, const std::string& osi, const std::string& token) {
        proto::DataHeader header;
        header.set_token(token);
        header.mutable_frame()->set_input(input);
        *header.mutable_frame()->mutable_time() = ToProto(cosim::Rational(static_cast<std::int64_t>(tick), 10));
        header.mutable_frame()->set_tick(tick);
        const std::string bytes = Encode(header);
        ASSERT_TRUE(engine_->SendParts({bytes, osi}, kTimeout));
    }

    void SendFrame(const std::uint32_t input, const std::uint64_t tick, const std::string& osi) { SendFrame(input, tick, osi, token_.Bytes()); }

    void SendTickEnd(const std::uint64_t tick) {
        proto::DataHeader header;
        header.set_token(token_.Bytes());
        header.mutable_tick_end()->set_tick(tick);
        *header.mutable_tick_end()->mutable_time() = ToProto(cosim::Rational(static_cast<std::int64_t>(tick - 1), 10));
        const std::string bytes = Encode(header);
        ASSERT_TRUE(engine_->SendParts({bytes}, kTimeout));
    }

    void SendRaw(const std::vector<std::string>& parts) {
        const std::vector<std::string_view> views(parts.begin(), parts.end());
        ASSERT_TRUE(engine_->SendParts(views, kTimeout));
    }

    // Waits for an update.
    std::optional<FrameSetUpdate> WaitForUpdate() {
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (auto update = receiver_->TakeUpdate()) {
                return update;
            }
            std::this_thread::sleep_for(5ms);
        }
        return std::nullopt;
    }

    // Sends a complete tick as a marker and waits for it, so everything sent before has been handled.
    std::optional<FrameSetUpdate> Sync(const std::uint64_t tick) {
        SendFrame(0, tick, SensorViewBytes(tick));
        SendTickEnd(tick);
        return WaitForUpdate();
    }

    std::size_t Warnings() const { return sink_->Count(report::Severity::kWarning); }

    std::unique_ptr<net::SocketFactory> factory_ = net::CreateZmqSocketFactory();
    SessionToken token_ = SessionToken::Random();
    std::shared_ptr<test::CollectingSink> sink_ = std::make_shared<test::CollectingSink>();
    std::shared_ptr<report::Reporter> reporter_ = [this] {
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink_);
        return reporter;
    }();
    std::atomic<int> notifications_ {0};
    std::unique_ptr<EngineStreamReceiver> receiver_;
    std::unique_ptr<net::MessageSocket> engine_;
};

TEST_F(EngineStreamReceiverTest, DeliversACompleteTickWithItsNormalizedMessages) {
    SendFrame(0, 1, SensorViewBytes(7));
    SendFrame(1, 1, SensorDataBytes());
    SendTickEnd(1);

    const auto update = WaitForUpdate();

    ASSERT_TRUE(update);
    EXPECT_EQ(update->tick, 1U);
    EXPECT_EQ(update->time, cosim::Rational(0));
    ASSERT_EQ(update->frames.size(), 2U);
    const LiveFrame& view = update->frames.at(0);
    EXPECT_EQ(view.time, cosim::Rational(1, 10));
    ASSERT_NE(view.data, nullptr);
    ASSERT_EQ(view.data->sensor_view_size(), 1);  // The SensorView is wrapped into a SensorData
    EXPECT_EQ(view.data->sensor_view(0).global_ground_truth().host_vehicle_id().value(), 7U);
    EXPECT_GE(notifications_.load(), 1);
    EXPECT_EQ(Warnings(), 0U);
}

TEST_F(EngineStreamReceiverTest, WaitsForTheTickEnd) {
    SendFrame(0, 1, SensorViewBytes(1));
    std::this_thread::sleep_for(100ms);

    EXPECT_FALSE(receiver_->TakeUpdate());
}

TEST_F(EngineStreamReceiverTest, MergesTicksTheGuiHasNotTakenIntoTheNewestMessages) {
    SendFrame(0, 1, SensorViewBytes(1));
    SendFrame(1, 1, SensorDataBytes());
    SendTickEnd(1);
    SendFrame(0, 2, SensorViewBytes(2));
    SendTickEnd(2);
    std::this_thread::sleep_for(200ms);

    const auto update = receiver_->TakeUpdate();

    ASSERT_TRUE(update);
    EXPECT_EQ(update->tick, 2U);
    ASSERT_EQ(update->frames.size(), 2U);
    EXPECT_EQ(update->frames.at(0).tick, 2U);
    EXPECT_EQ(update->frames.at(0).data->sensor_view(0).global_ground_truth().host_vehicle_id().value(), 2U);
    EXPECT_EQ(update->frames.at(1).tick, 1U);
}

TEST_F(EngineStreamReceiverTest, KeepsEveryMessageOfMergedTicksInOrder) {
    SendFrame(0, 1, SensorViewBytes(1));
    SendFrame(1, 1, SensorDataBytes());
    SendTickEnd(1);
    SendFrame(0, 2, SensorViewBytes(2));
    SendTickEnd(2);
    std::this_thread::sleep_for(200ms);

    const auto update = receiver_->TakeUpdate();

    ASSERT_TRUE(update);
    ASSERT_EQ(update->messages.size(), 3U);
    EXPECT_EQ(update->messages[0].input, 0U);
    EXPECT_EQ(update->messages[0].frame.tick, 1U);
    EXPECT_EQ(update->messages[1].input, 1U);
    EXPECT_EQ(update->messages[2].input, 0U);
    EXPECT_EQ(update->messages[2].frame.tick, 2U);
}

TEST_F(EngineStreamReceiverTest, KeepsABoundedNumberOfMessagesWhileTheGuiIsBusy) {
    const auto ticks = static_cast<std::uint64_t>(EngineStreamReceiver::kMaximumUpdateMessages) + 5;
    for (std::uint64_t tick = 1; tick <= ticks; ++tick) {
        SendFrame(0, tick, SensorViewBytes(tick));
        SendTickEnd(tick);
    }
    std::this_thread::sleep_for(300ms);

    const auto update = receiver_->TakeUpdate();

    ASSERT_TRUE(update);
    EXPECT_EQ(update->tick, ticks);
    ASSERT_EQ(update->messages.size(), EngineStreamReceiver::kMaximumUpdateMessages);
    EXPECT_EQ(update->messages.back().frame.tick, ticks);
    EXPECT_EQ(update->messages.front().frame.tick, ticks - EngineStreamReceiver::kMaximumUpdateMessages + 1);
}

TEST_F(EngineStreamReceiverTest, DiscardsATickWithoutTickEnd) {
    // A tick interrupted by a stop has no TickEnd; its messages are incomplete.
    SendFrame(1, 1, SensorDataBytes());
    SendFrame(0, 2, SensorViewBytes(2));
    SendTickEnd(2);

    const auto update = WaitForUpdate();

    ASSERT_TRUE(update);
    ASSERT_EQ(update->frames.size(), 1U);
    EXPECT_EQ(update->frames.count(0), 1U);
}

TEST_F(EngineStreamReceiverTest, DropsMessagesWithAnotherToken) {
    SendFrame(1, 1, SensorDataBytes(), SessionToken::Random().Bytes());

    const auto update = Sync(1);

    ASSERT_TRUE(update);
    EXPECT_EQ(update->frames.count(1), 0U);
    EXPECT_EQ(Warnings(), 1U);
}

TEST_F(EngineStreamReceiverTest, DropsOversizedAndUnreadableHeaders) {
    SendRaw({std::string(EngineStreamReceiver::kMaximumHeaderSize + 1, 'x'), "osi"});
    SendRaw({std::string("\xff\xff\xff", 3)});

    ASSERT_TRUE(Sync(1));

    EXPECT_EQ(Warnings(), 2U);
}

TEST_F(EngineStreamReceiverTest, DropsMessagesWhosePartsDoNotMatchTheirHeader) {
    proto::DataHeader header;
    header.set_token(token_.Bytes());
    header.mutable_frame()->set_input(0);
    *header.mutable_frame()->mutable_time() = ToProto(cosim::Rational(0));
    header.mutable_frame()->set_tick(1);
    SendRaw({Encode(header)});

    ASSERT_TRUE(Sync(1));

    EXPECT_EQ(Warnings(), 1U);
}

TEST_F(EngineStreamReceiverTest, DropsMessagesOfUnknownInputs) {
    SendFrame(5, 1, SensorDataBytes());

    const auto update = Sync(1);

    ASSERT_TRUE(update);
    EXPECT_EQ(update->frames.count(5), 0U);
    EXPECT_EQ(Warnings(), 1U);
}

TEST_F(EngineStreamReceiverTest, ReportsAnUndecodableMessageWithItsStream) {
    SendFrame(1, 1, std::string("\xff\xff\xff\xff", 4));

    const auto update = Sync(1);

    ASSERT_TRUE(update);
    EXPECT_EQ(update->frames.count(1), 0U);
    ASSERT_EQ(Warnings(), 1U);
    EXPECT_EQ(sink_->Reports().back().source, "sensor.Out");
}

TEST_F(EngineStreamReceiverTest, TracksTheTimeOfTheLastMessage) {
    const auto before = receiver_->LastMessageTime();

    ASSERT_TRUE(Sync(1));

    EXPECT_GT(receiver_->LastMessageTime(), before);
}

// The parallel decoding: messages are decoded on worker threads but applied in receive order, and the receiver
// reads no more than kMaximumInFlightMessages ahead of what it applied. A fake socket counts what was read, and an
// injected decoder controls how long every message takes.

// A data socket whose messages are queued by the test.
class FakeDataSocket final : public net::MessageSocket {
   public:
    struct Inbox {
        std::mutex mutex;
        std::deque<std::vector<std::string>> messages;
        std::atomic<std::size_t> received {0};
        bool fail_when_empty = false;  // the socket fails once every queued message was read

        void Push(std::vector<std::string> parts) {
            const std::lock_guard lock(mutex);
            messages.push_back(std::move(parts));
        }
    };

    explicit FakeDataSocket(std::shared_ptr<Inbox> inbox) : inbox_(std::move(inbox)) {}

    void Connect(const std::string& /*endpoint*/) override {}

    void Bind(const std::string& /*endpoint*/) override {}

    [[nodiscard]] std::string LastEndpoint() const override { return "tcp://127.0.0.1:1"; }

    bool Send(std::string_view /*message*/) override { return false; }

    std::optional<std::string> Receive(std::chrono::milliseconds /*timeout*/) override { return std::nullopt; }

    bool SendParts(const std::vector<std::string_view>& /*parts*/, std::chrono::milliseconds /*timeout*/) override { return false; }

    std::optional<std::vector<std::string>> ReceiveParts(const std::chrono::milliseconds timeout) override {
        {
            const std::lock_guard lock(inbox_->mutex);
            if (!inbox_->messages.empty()) {
                std::vector<std::string> parts = std::move(inbox_->messages.front());
                inbox_->messages.pop_front();
                ++inbox_->received;
                return parts;
            }
            if (inbox_->fail_when_empty) {
                throw net::SocketError("the socket was closed");
            }
        }
        std::this_thread::sleep_for(std::min(timeout, std::chrono::milliseconds(2)));
        return std::nullopt;
    }

   private:
    std::shared_ptr<Inbox> inbox_;
};

// Holds back the decoders until it is opened.
class Gate {
   public:
    void Wait() {
        std::unique_lock lock(mutex_);
        opened_.wait(lock, [this] { return open_; });
    }

    void Open() {
        {
            const std::lock_guard lock(mutex_);
            open_ = true;
        }
        opened_.notify_all();
    }

   private:
    std::mutex mutex_;
    std::condition_variable opened_;
    bool open_ = false;
};

class ParallelDecodingTest : public ::testing::Test {
   protected:
    void TearDown() override {
        gate_.Open();
        receiver_.reset();
    }

    // Starts the receiver with a decoder that runs `before` and then decodes as usual.
    template <typename Before>
    void Start(Before before) {
        auto decoder = [before = std::move(before), this](const std::string_view bytes, const osi::OsiMessageType type, osi::MessageArenaPool& pool) {
            ++decodes_started_;
            before(bytes);
            return net::Decode(bytes, type, pool);
        };
        receiver_ = std::make_unique<EngineStreamReceiver>(std::make_unique<FakeDataSocket>(inbox_), token_, reporter_, [this] { ++notifications_; }, decoder);
        receiver_->SetStreams({Stream(0, "source", "SensorView"), Stream(1, "sensor", "SensorData")});
    }

    void PushFrame(const std::uint32_t input, const std::uint64_t tick, const std::string& osi) {
        proto::DataHeader header;
        header.set_token(token_.Bytes());
        header.mutable_frame()->set_input(input);
        *header.mutable_frame()->mutable_time() = ToProto(cosim::Rational(static_cast<std::int64_t>(tick), 10));
        header.mutable_frame()->set_tick(tick);
        inbox_->Push({Encode(header), osi});
    }

    void PushTickEnd(const std::uint64_t tick) {
        proto::DataHeader header;
        header.set_token(token_.Bytes());
        header.mutable_tick_end()->set_tick(tick);
        *header.mutable_tick_end()->mutable_time() = ToProto(cosim::Rational(static_cast<std::int64_t>(tick), 10));
        inbox_->Push({Encode(header)});
    }

    template <typename Condition>
    static bool Eventually(Condition condition) {
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (!condition()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    // Takes the updates until one ends with the tick, and returns all their messages in order.
    std::vector<InputFrame> MessagesUntil(const std::uint64_t tick) {
        std::vector<InputFrame> messages;
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (auto update = receiver_->TakeUpdate()) {
                messages.insert(messages.end(), update->messages.begin(), update->messages.end());
                if (update->tick == tick) {
                    return messages;
                }
            }
            std::this_thread::sleep_for(2ms);
        }
        ADD_FAILURE() << "no update for tick " << tick;
        return messages;
    }

    std::shared_ptr<FakeDataSocket::Inbox> inbox_ = std::make_shared<FakeDataSocket::Inbox>();
    SessionToken token_ = SessionToken::Random();
    std::shared_ptr<test::CollectingSink> sink_ = std::make_shared<test::CollectingSink>();
    std::shared_ptr<report::Reporter> reporter_ = [this] {
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink_);
        return reporter;
    }();
    Gate gate_;
    std::atomic<int> decodes_started_ {0};
    std::atomic<int> notifications_ {0};
    std::unique_ptr<EngineStreamReceiver> receiver_;
};

TEST_F(ParallelDecodingTest, AppliesInReceiveOrderWhenALaterFrameDecodesFaster) {
    const std::string slow = SensorViewBytes(1);
    std::mutex mutex;
    std::vector<std::string> finished;
    Start([&](const std::string_view bytes) {
        if (bytes == slow) {
            std::this_thread::sleep_for(200ms);
        }
        const std::lock_guard lock(mutex);
        finished.emplace_back(bytes);
    });

    PushFrame(0, 1, slow);
    PushTickEnd(1);
    PushFrame(0, 2, SensorViewBytes(2));
    PushTickEnd(2);
    const std::vector<InputFrame> messages = MessagesUntil(2);

    {
        const std::lock_guard lock(mutex);
        ASSERT_EQ(finished.size(), 2U);
        EXPECT_EQ(finished.back(), slow);  // the later frame was decoded first
    }
    ASSERT_EQ(messages.size(), 2U);
    EXPECT_EQ(messages[0].frame.tick, 1U);
    EXPECT_EQ(messages[0].frame.data->sensor_view(0).global_ground_truth().host_vehicle_id().value(), 1U);
    EXPECT_EQ(messages[1].frame.tick, 2U);
    EXPECT_EQ(messages[1].frame.data->sensor_view(0).global_ground_truth().host_vehicle_id().value(), 2U);
    EXPECT_EQ(sink_->Count(report::Severity::kWarning), 0U);
}

TEST_F(ParallelDecodingTest, ATickEndWaitsForTheFramesBeforeIt) {
    Start([this](std::string_view /*bytes*/) { gate_.Wait(); });

    PushFrame(0, 1, SensorViewBytes(1));
    PushFrame(1, 1, SensorDataBytes());
    PushTickEnd(1);
    std::this_thread::sleep_for(100ms);
    EXPECT_FALSE(receiver_->TakeUpdate());
    EXPECT_EQ(notifications_.load(), 0);

    gate_.Open();
    const std::vector<InputFrame> messages = MessagesUntil(1);

    ASSERT_EQ(messages.size(), 2U);
    EXPECT_EQ(messages[0].input, 0U);
    EXPECT_EQ(messages[1].input, 1U);
}

TEST_F(ParallelDecodingTest, ReadsNoMoreThanTheBoundAheadOfWhatItApplied) {
    Start([this](std::string_view /*bytes*/) { gate_.Wait(); });
    constexpr std::uint64_t kTicks = 5;
    for (std::uint64_t tick = 1; tick <= kTicks; ++tick) {
        PushFrame(0, tick, SensorViewBytes(tick));
        PushTickEnd(tick);
    }

    ASSERT_TRUE(Eventually([this] { return inbox_->received.load() == EngineStreamReceiver::kMaximumInFlightMessages; }));
    ASSERT_TRUE(Eventually([this] { return static_cast<std::size_t>(decodes_started_.load()) == EngineStreamReceiver::kDecodeThreads; }));
    // Nothing more is read while the bound is reached.
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(inbox_->received.load(), EngineStreamReceiver::kMaximumInFlightMessages);

    gate_.Open();
    const std::vector<InputFrame> messages = MessagesUntil(kTicks);

    // Lossless: every frame arrives, in order.
    EXPECT_EQ(inbox_->received.load(), 2 * kTicks);
    ASSERT_EQ(messages.size(), kTicks);
    for (std::uint64_t tick = 1; tick <= kTicks; ++tick) {
        EXPECT_EQ(messages[tick - 1].frame.tick, tick);
    }
}

TEST_F(ParallelDecodingTest, StopsCleanlyWithDecodingInFlight) {
    std::atomic<bool> decoding {false};
    Start([&decoding](std::string_view /*bytes*/) {
        decoding = true;
        std::this_thread::sleep_for(200ms);
    });
    PushFrame(0, 1, SensorViewBytes(1));
    PushFrame(1, 1, SensorDataBytes());
    PushTickEnd(1);
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while (!decoding && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
    }
    ASSERT_TRUE(decoding);

    receiver_.reset();

    // The decoded frames were abandoned: nothing was applied after the stop.
    EXPECT_EQ(notifications_.load(), 0);
}

TEST_F(ParallelDecodingTest, ReportsAnUndecodableMessageInOrderWithItsStream) {
    Start([](std::string_view /*bytes*/) {});

    PushFrame(1, 1, std::string("\xff\xff\xff\xff", 4));
    PushFrame(0, 1, SensorViewBytes(1));
    PushTickEnd(1);
    const std::vector<InputFrame> messages = MessagesUntil(1);

    ASSERT_EQ(messages.size(), 1U);
    EXPECT_EQ(messages[0].input, 0U);
    ASSERT_EQ(sink_->Count(report::Severity::kWarning), 1U);
    EXPECT_EQ(sink_->Reports().back().source, "sensor.Out");
}

TEST_F(ParallelDecodingTest, StopsCleanlyWhileTheBoundIsReached) {
    Start([this](std::string_view /*bytes*/) { gate_.Wait(); });
    for (std::uint64_t tick = 1; tick <= 4; ++tick) {
        PushFrame(0, tick, SensorViewBytes(tick));
        PushTickEnd(tick);
    }
    ASSERT_TRUE(Eventually([this] { return inbox_->received.load() == EngineStreamReceiver::kMaximumInFlightMessages; }));

    // The receive thread waits for space and the workers for the gate; the gate opens only after the stop.
    std::thread opener([this] {
        std::this_thread::sleep_for(50ms);
        gate_.Open();
    });
    receiver_.reset();
    opener.join();

    EXPECT_EQ(notifications_.load(), 0);
}

TEST_F(ParallelDecodingTest, AppliesWhatWasReceivedBeforeTheSocketFailed) {
    Start([](std::string_view /*bytes*/) { std::this_thread::sleep_for(20ms); });
    PushFrame(0, 1, SensorViewBytes(1));
    PushTickEnd(1);
    PushFrame(0, 2, SensorViewBytes(2));
    PushTickEnd(2);
    {
        const std::lock_guard lock(inbox_->mutex);
        inbox_->fail_when_empty = true;
    }

    ASSERT_TRUE(Eventually([this] { return receiver_->Failed(); }));

    // Both ticks were applied before the failure was reported.
    const auto update = receiver_->TakeUpdate();
    ASSERT_TRUE(update);
    EXPECT_EQ(update->tick, 2U);
    EXPECT_EQ(update->messages.size(), 2U);
    EXPECT_EQ(sink_->Count(report::Severity::kError), 1U);
    EXPECT_EQ(sink_->Reports().back().severity, report::Severity::kError);
    EXPECT_GE(notifications_.load(), 2);
}

/// Records what Failed() returned while the receiver reported its Error.
class FailedWhileReportingSink final : public report::ReportSink {
   public:
    explicit FailedWhileReportingSink(const std::unique_ptr<EngineStreamReceiver>& receiver) : receiver_(receiver) {}

    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        if (report.severity == report::Severity::kError) {
            failed_while_reporting = receiver_->Failed();
            reported = true;
        }
    }

    std::atomic<bool> reported {false};
    std::atomic<bool> failed_while_reporting {false};

   private:
    const std::unique_ptr<EngineStreamReceiver>& receiver_;
};

TEST_F(ParallelDecodingTest, TellsItFailedOnlyOnceTheErrorIsReported) {
    // The GUI acts on Failed() at once; the Error must already be reported then.
    const auto sink = std::make_shared<FailedWhileReportingSink>(receiver_);
    reporter_->AddSink(sink);
    Start([](std::string_view /*bytes*/) {});
    {
        const std::lock_guard lock(inbox_->mutex);
        inbox_->fail_when_empty = true;
    }

    ASSERT_TRUE(Eventually([this] { return receiver_->Failed(); }));
    EXPECT_TRUE(sink->reported);
    EXPECT_FALSE(sink->failed_while_reporting);
    EXPECT_EQ(sink_->Count(report::Severity::kError), 1U);
}

TEST_F(ParallelDecodingTest, SkipsAMessageWhoseDecoderThrows) {
    const std::string throwing = SensorViewBytes(1);
    Start([&throwing](const std::string_view bytes) {
        if (bytes == throwing) {
            throw std::runtime_error("out of memory");
        }
    });

    PushFrame(0, 1, throwing);
    PushTickEnd(1);
    PushFrame(0, 2, SensorViewBytes(2));
    PushTickEnd(2);
    const std::vector<InputFrame> messages = MessagesUntil(2);

    ASSERT_EQ(messages.size(), 1U);
    EXPECT_EQ(messages[0].frame.tick, 2U);
    ASSERT_EQ(sink_->Count(report::Severity::kWarning), 1U);
    EXPECT_EQ(sink_->Reports().back().source, "source.Out");
    EXPECT_FALSE(receiver_->Failed());
}

// The version of a stream is checked once, though its messages are decoded on several threads.
TEST_F(ParallelDecodingTest, ChecksTheVersionOfAStreamOnce) {
    Start([](std::string_view /*bytes*/) {});
    // Every message has another old version, so every check would give a report of its own.
    for (std::uint64_t tick = 1; tick <= 6; ++tick) {
        osi3::SensorData old_version;
        old_version.mutable_version()->set_version_major(3);
        old_version.mutable_version()->set_version_minor(0);
        old_version.mutable_version()->set_version_patch(static_cast<std::uint32_t>(tick));
        old_version.mutable_timestamp()->set_seconds(1);
        PushFrame(1, tick, old_version.SerializeAsString());
        PushTickEnd(tick);
    }

    MessagesUntil(6);

    std::size_t version_reports = 0;
    for (const auto& report : sink_->Reports()) {
        version_reports += report.source == "sensor.Out" ? 1 : 0;
    }
    EXPECT_EQ(version_reports, 1U);
}

}  // namespace
}  // namespace vecosim::link
