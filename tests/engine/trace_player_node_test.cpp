// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The timing of the trace player with messages in memory: which message is sent in which step, the step size taken
// from the trace, and traces with missing or decreasing timestamps.

#include "engine/trace_player_node.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "osi_sensorview.pb.h"
#include "osi_sensorviewconfiguration.pb.h"
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "cosim/system_model.h"
#include "osi/trace_reader.h"
#include "support/collecting_reporter.h"

namespace vecosim::engine {

namespace {

constexpr std::int64_t kNanosecondsPerMillisecond = 1'000'000;
constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;

/// A trace in memory.
class MemorySource final : public TraceSource {
   public:
    explicit MemorySource(std::vector<std::string> messages, const osi::OsiMessageType type = osi::OsiMessageType::kSensorView) : messages_(std::move(messages)), type_(type) {}

    [[nodiscard]] osi::OsiMessageType MessageType() const override { return type_; }

    [[nodiscard]] std::string OsiVersion() const override { return "3.8.0"; }

    [[nodiscard]] std::string Description() const override { return "memory"; }

    std::optional<std::string> Next() override {
        if (next_ >= messages_.size()) {
            return std::nullopt;
        }
        if (fail_at && next_ == *fail_at) {
            throw osi::TraceError("read error");
        }
        return messages_[next_++];
    }

    std::optional<std::size_t> fail_at;  ///< Index of the message whose reading fails.

   private:
    std::vector<std::string> messages_;
    osi::OsiMessageType type_;
    std::size_t next_ = 0;
};

// A SensorView with a timestamp in milliseconds (none for a negative value) and its number as host vehicle id.
std::string View(const std::uint64_t number, const std::int64_t milliseconds) {
    osi3::SensorView view;
    view.mutable_version()->set_version_major(3);
    if (milliseconds >= 0) {
        const std::int64_t nanoseconds = milliseconds * kNanosecondsPerMillisecond;
        view.mutable_timestamp()->set_seconds(nanoseconds / kNanosecondsPerSecond);
        view.mutable_timestamp()->set_nanos(static_cast<std::uint32_t>(nanoseconds % kNanosecondsPerSecond));
    }
    view.mutable_host_vehicle_id()->set_value(number);
    return view.SerializeAsString();
}

// Views 1..count with timestamps start, start + interval, ... in milliseconds.
std::vector<std::string> Views(const std::size_t count, const std::int64_t start_ms, const std::int64_t interval_ms) {
    std::vector<std::string> views;
    for (std::size_t index = 0; index < count; ++index) {
        views.push_back(View(index + 1, start_ms + (static_cast<std::int64_t>(index) * interval_ms)));
    }
    return views;
}

std::uint64_t Number(const cosim::OsiBufferPtr& buffer) {
    osi3::SensorView view;
    EXPECT_TRUE(buffer && view.ParseFromArray(buffer->Data(), static_cast<int>(buffer->Size())));
    return view.host_vehicle_id().value();
}

cosim::Rational Seconds(const std::int64_t numerator, const std::int64_t denominator = 1) { return {numerator, denominator}; }

class TracePlayerNodeTest : public ::testing::Test {
   protected:
    std::unique_ptr<TracePlayerNode> Player(std::vector<std::string> messages, const std::optional<cosim::Rational>& step = std::nullopt) {
        return std::make_unique<TracePlayerNode>("Player", std::make_unique<MemorySource>(std::move(messages)), step, collecting_.reporter);
    }

    // The numbers of the messages sent in each step until the player finishes (at most max_steps), starting at start.
    static std::vector<std::uint64_t> Play(TracePlayerNode& player, const cosim::Rational& start = cosim::Rational(), const std::size_t max_steps = 100) {
        player.Initialize(cosim::InitContext {start, std::nullopt});
        const std::vector<cosim::OsiBufferPtr> initial = player.FinishInitialization({});
        EXPECT_EQ(initial.size(), 1U);
        std::vector<std::uint64_t> sent;
        const cosim::Rational period = *player.Period();
        for (std::size_t step = 0; step < max_steps; ++step) {
            const cosim::StepOutcome outcome = player.Step({}, start + (cosim::Rational(static_cast<std::int64_t>(step)) * period), period);
            EXPECT_EQ(outcome.outputs.size(), 1U);
            sent.push_back(Number(outcome.outputs.at(0)));
            if (outcome.status == cosim::StepStatus::kFinished) {
                break;
            }
            EXPECT_EQ(outcome.status, cosim::StepStatus::kOk);
        }
        return sent;
    }

    [[nodiscard]] bool Reported(const report::Severity severity, const std::string& text) const {
        const std::vector<report::Report> reports = collecting_.sink->Reports();
        return std::any_of(reports.begin(), reports.end(),
                           [&](const report::Report& report) { return report.severity == severity && report.message.find(text) != std::string::npos; });
    }

    test::CollectingReporter collecting_;
};

}  // namespace

TEST_F(TracePlayerNodeTest, HasOneOutputOfTheTraceTypeAndNoInputs) {
    auto player = Player(Views(3, 0, 100));
    EXPECT_TRUE(player->Inputs().empty());
    ASSERT_EQ(player->Outputs().size(), 1U);
    EXPECT_EQ(player->Outputs()[0].name, "OSMPOut");
    EXPECT_EQ(player->Outputs()[0].message_type, "SensorView");
}

TEST_F(TracePlayerNodeTest, StepsAtTheIntervalOfTheTraceAndSendsOneMessagePerStep) {
    auto player = Player(Views(5, 10'000, 100));
    EXPECT_EQ(player->Period(), Seconds(1, 10));
    EXPECT_TRUE(player->PlaysByTimestamps());
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 2, 3, 4, 5}));
}

TEST_F(TracePlayerNodeTest, TheIntervalIsTheMedianSoThatAGapDoesNotChangeIt) {
    auto player = Player({View(1, 0), View(2, 50), View(3, 100), View(4, 1000), View(5, 1050), View(6, 1100)});
    EXPECT_EQ(player->Period(), Seconds(1, 20));
}

TEST_F(TracePlayerNodeTest, TheFirstMessageIsTheInitialOutput) {
    auto player = Player(Views(2, 0, 100));
    player->Initialize(cosim::InitContext {cosim::Rational(), std::nullopt});
    const std::vector<cosim::OsiBufferPtr> initial = player->FinishInitialization({});
    ASSERT_EQ(initial.size(), 1U);
    EXPECT_EQ(Number(initial[0]), 1U);
}

TEST_F(TracePlayerNodeTest, AShorterStepSizeHoldsEachMessageUntilTheNextIsDue) {
    auto player = Player(Views(3, 0, 100), Seconds(1, 20));
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 1, 2, 2, 3}));
}

TEST_F(TracePlayerNodeTest, ALongerStepSizeSkipsMessagesAndSaysSo) {
    auto player = Player(Views(5, 0, 100), Seconds(1, 5));
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 3, 5}));
    player->Shutdown();
    EXPECT_TRUE(Reported(report::Severity::kInfo, "Played 3 messages (2 skipped"));
}

TEST_F(TracePlayerNodeTest, TheFirstMessageIsAlignedToTheStartTimeOfTheRun) {
    auto player = Player(Views(3, 7'000, 100));
    EXPECT_EQ(Play(*player, Seconds(2)), (std::vector<std::uint64_t> {1, 2, 3}));
}

TEST_F(TracePlayerNodeTest, ATraceOfOneMessageFinishesInTheFirstStep) {
    auto player = Player({View(1, 5)});
    EXPECT_EQ(player->Period(), cosim::DefaultStepSize());
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1}));
}

TEST_F(TracePlayerNodeTest, ATraceWithoutTimestampsIsPlayedOneMessagePerStep) {
    auto player = Player({View(1, -1), View(2, -1), View(3, -1)}, Seconds(1, 30));
    EXPECT_FALSE(player->PlaysByTimestamps());
    EXPECT_EQ(player->Period(), Seconds(1, 30));
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 2, 3}));
    EXPECT_TRUE(Reported(report::Severity::kInfo, "no increasing timestamps"));
}

TEST_F(TracePlayerNodeTest, ATraceWithEqualTimestampsUsesTheDefaultStepSize) {
    auto player = Player({View(1, 0), View(2, 0), View(3, 0)});
    EXPECT_FALSE(player->PlaysByTimestamps());
    EXPECT_EQ(player->Period(), cosim::DefaultStepSize());
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 2, 3}));
}

TEST_F(TracePlayerNodeTest, AMessageGoingBackInTimeIsPlayedWithTheOneBeforeAndReportedOnce) {
    auto player = Player({View(1, 0), View(2, 100), View(3, 50), View(4, 40), View(5, 200)});
    EXPECT_EQ(Play(*player), (std::vector<std::uint64_t> {1, 4, 5}));
    std::size_t warnings = 0;
    for (const report::Report& report : collecting_.sink->Reports()) {
        warnings += report.severity == report::Severity::kWarning ? 1 : 0;
    }
    EXPECT_EQ(warnings, 1U);
    EXPECT_TRUE(Reported(report::Severity::kWarning, "Message 3 of memory has a timestamp earlier"));
}

TEST_F(TracePlayerNodeTest, MessagesBeyondTheIntervalSampleArePlayedToo) {
    const std::size_t count = TracePlayerNode::kIntervalSampleSize * 3;
    auto player = Player(Views(count, 0, 10));
    const std::vector<std::uint64_t> sent = Play(*player);
    ASSERT_EQ(sent.size(), count);
    EXPECT_EQ(sent.back(), count);
}

TEST_F(TracePlayerNodeTest, AnEmptyTraceCannotBePlayed) { EXPECT_THROW(Player({}), osi::TraceError); }

TEST_F(TracePlayerNodeTest, AMalformedMessageIsReportedWhenItIsRead) { EXPECT_THROW(Player({View(1, 0), std::string("\xFF\xFF\xFF", 3)}), osi::TraceError); }

TEST_F(TracePlayerNodeTest, AReadErrorDuringTheRunStopsItWithAReport) {
    auto source = std::make_unique<MemorySource>(Views(TracePlayerNode::kIntervalSampleSize + 5, 0, 10));
    source->fail_at = TracePlayerNode::kIntervalSampleSize + 2;
    TracePlayerNode player("Player", std::move(source), std::nullopt, collecting_.reporter);
    player.Initialize(cosim::InitContext {});
    player.FinishInitialization({});
    try {
        for (std::int64_t step = 0; step < 100; ++step) {
            player.Step({}, cosim::Rational(step, 100), cosim::Rational(1, 100));
        }
        FAIL() << "no error";
    } catch (const cosim::RuntimeError& error) {
        EXPECT_EQ(error.Report().source, "Player");
        EXPECT_NE(error.Report().message.find("read error"), std::string::npos);
    }
}

TEST_F(TracePlayerNodeTest, MessagesWithoutTimestampFieldArePlayedOnePerStep) {
    osi3::SensorViewConfiguration configuration;
    configuration.mutable_version()->set_version_major(3);
    const std::string message = configuration.SerializeAsString();
    const TracePlayerNode player("Player", std::make_unique<MemorySource>(std::vector<std::string> {message, message}, osi::OsiMessageType::kSensorViewConfiguration), std::nullopt,
                                 collecting_.reporter);
    EXPECT_FALSE(player.PlaysByTimestamps());
    EXPECT_EQ(player.Outputs()[0].message_type, "SensorViewConfiguration");
}

TEST_F(TracePlayerNodeTest, ShutdownReportsThePlayedMessages) {
    auto player = Player(Views(3, 0, 100));
    Play(*player);
    player->Shutdown();
    EXPECT_TRUE(Reported(report::Severity::kInfo, "Played 3 messages of memory."));
}

}  // namespace vecosim::engine
