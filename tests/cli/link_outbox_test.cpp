// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/link_outbox.h"

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "report/reporter.h"

namespace vecosim::cli {
namespace {

namespace proto = link::proto;

proto::ControlMessage Progress(const std::uint64_t ticks) {
    proto::ControlMessage message;
    message.mutable_progress()->set_ticks(ticks);
    return message;
}

std::vector<proto::ControlMessage> SendAll(LinkOutbox& outbox) {
    std::vector<proto::ControlMessage> sent;
    EXPECT_TRUE(outbox.SendPending([&sent](const proto::ControlMessage& message) {
        sent.push_back(message);
        return true;
    }));
    return sent;
}

TEST(LinkOutboxTest, SendsInOrderAndKeepsWhatCannotBeSent) {
    LinkOutbox outbox;
    outbox.Post(Progress(1));
    outbox.PostReport({report::Severity::kWarning, "sensor", "careful", "hint"}, 3);
    outbox.Post(Progress(2));

    int accepted = 1;
    EXPECT_FALSE(outbox.SendPending([&accepted](const proto::ControlMessage&) { return accepted-- > 0; }));
    EXPECT_FALSE(outbox.Empty());

    const auto rest = SendAll(outbox);
    ASSERT_EQ(rest.size(), 2U);
    EXPECT_EQ(rest[0].report().source(), "sensor");
    EXPECT_EQ(rest[0].report().occurrences(), 3U);
    EXPECT_EQ(rest[1].progress().ticks(), 2U);
    EXPECT_TRUE(outbox.Empty());
}

TEST(LinkOutboxTest, DropsReportsBeyondTheLimitButKeepsTheStatus) {
    LinkOutbox outbox(4);
    for (int index = 0; index < 10; ++index) {
        outbox.PostReport({report::Severity::kInfo, "fmu", "log " + std::to_string(index), ""}, 1);
        outbox.Post(Progress(static_cast<std::uint64_t>(index)));
    }

    const auto sent = SendAll(outbox);

    std::size_t reports = 0;
    std::size_t progress = 0;
    for (const auto& message : sent) {
        reports += message.has_report() ? 1 : 0;
        progress += message.has_progress() ? 1 : 0;
    }
    EXPECT_EQ(progress, 4U) << "the last one replaced by every newer one";
    EXPECT_EQ(sent.back().progress().ticks(), 9U);
    EXPECT_EQ(reports, 4U);
    EXPECT_FALSE(outbox.Empty()) << "the summary of the dropped reports follows";
    const auto summary = SendAll(outbox);
    ASSERT_EQ(summary.size(), 1U);
    EXPECT_EQ(summary[0].report().severity(), proto::SEVERITY_WARNING);
    EXPECT_NE(summary[0].report().message().find("6 messages"), std::string::npos) << summary[0].report().message();
    EXPECT_TRUE(outbox.Empty());
}

TEST(LinkOutboxTest, AWaitingProgressIsReplacedByANewerOne) {
    LinkOutbox outbox;
    outbox.Post(Progress(1));
    outbox.Post(Progress(2));
    outbox.PostReport({report::Severity::kInfo, "fmu", "log", ""}, 1);
    outbox.Post(Progress(3));

    const auto sent = SendAll(outbox);

    ASSERT_EQ(sent.size(), 3U);
    EXPECT_EQ(sent[0].progress().ticks(), 2U);
    EXPECT_TRUE(sent[1].has_report());
    EXPECT_EQ(sent[2].progress().ticks(), 3U);
}

TEST(ForwardingSinkTest, ForwardsEveryReportOfTheReporter) {
    // First occurrences and repeat summaries.
    LinkOutbox outbox;
    report::Reporter reporter;
    reporter.AddSink(std::make_shared<ForwardingSink>(outbox));

    reporter.Submit({report::Severity::kError, "sensor", "failed", "fix it"});
    reporter.Submit({report::Severity::kError, "sensor", "failed", "fix it"});
    reporter.FlushRepeats();

    const auto sent = SendAll(outbox);
    ASSERT_EQ(sent.size(), 2U);
    EXPECT_EQ(sent[0].report().severity(), proto::SEVERITY_ERROR);
    EXPECT_EQ(sent[0].report().hint(), "fix it");
    EXPECT_EQ(sent[1].report().occurrences(), 2U);
}

}  // namespace
}  // namespace vecosim::cli
