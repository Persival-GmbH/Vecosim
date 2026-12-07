// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/reporter.h"

#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::report {
namespace {

class RecordingSink : public ReportSink {
   public:
    void OnReport(const Report& report, const std::size_t occurrences) override { calls_.emplace_back(report, occurrences); }

    [[nodiscard]] const std::vector<std::pair<Report, std::size_t>>& Calls() const { return calls_; }

   private:
    std::vector<std::pair<Report, std::size_t>> calls_;
};

class ForwardingSink : public ReportSink {
   public:
    explicit ForwardingSink(Reporter& reporter) : reporter_(&reporter) {}

    void OnReport(const Report& report, std::size_t /*occurrences*/) override {
        if (report.source != "sink") {
            reporter_->Submit({Severity::kInfo, "sink", "Forwarded.", ""});
        }
    }

   private:
    Reporter* reporter_;
};

Report MissingAsset() { return {Severity::kWarning, "car.xoma", "Model not found.", "Add a search path."}; }

TEST(ReporterTest, ForwardsFirstOccurrenceToAllSinks) {
    Reporter reporter;
    const auto first = std::make_shared<RecordingSink>();
    const auto second = std::make_shared<RecordingSink>();
    reporter.AddSink(first);
    reporter.AddSink(second);

    reporter.Submit(MissingAsset());

    ASSERT_EQ(first->Calls().size(), 1U);
    ASSERT_EQ(second->Calls().size(), 1U);
    EXPECT_EQ(first->Calls()[0].first.message, "Model not found.");
    EXPECT_EQ(first->Calls()[0].second, 1U);
}

TEST(ReporterTest, CountsRepeatsWithoutForwardingThem) {
    Reporter reporter;
    const auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);

    reporter.Submit(MissingAsset());
    reporter.Submit(MissingAsset());
    reporter.Submit(MissingAsset());

    EXPECT_EQ(sink->Calls().size(), 1U);
}

TEST(ReporterTest, FlushRepeatsReportsTotalAndResetsCounters) {
    Reporter reporter;
    const auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);
    reporter.Submit(MissingAsset());
    reporter.Submit(MissingAsset());
    reporter.Submit({Severity::kInfo, "trace.osi", "Opened.", ""});

    reporter.FlushRepeats();
    reporter.Submit(MissingAsset());

    ASSERT_EQ(sink->Calls().size(), 4U);
    EXPECT_EQ(sink->Calls()[2].first.message, "Model not found.");
    EXPECT_EQ(sink->Calls()[2].second, 2U);
    EXPECT_EQ(sink->Calls()[3].second, 1U);
}

TEST(ReporterTest, CountsSeveralOccurrencesAtOnce) {
    // The repeat total of another process (the engine) adds to the count of its first occurrence.
    Reporter reporter;
    auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);

    reporter.Submit(MissingAsset());
    reporter.Submit(MissingAsset(), 4);
    reporter.FlushRepeats();

    ASSERT_EQ(sink->Calls().size(), 2U);
    EXPECT_EQ(sink->Calls()[0].second, 1U);
    EXPECT_EQ(sink->Calls()[1].second, 5U);
}

TEST(ReporterTest, ForwardsAnUnknownReportWithSeveralOccurrencesOnce) {
    Reporter reporter;
    auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);

    reporter.Submit(MissingAsset(), 3);
    ASSERT_EQ(sink->Calls().size(), 1U);
    EXPECT_EQ(sink->Calls()[0].second, 1U);
    reporter.FlushRepeats();

    ASSERT_EQ(sink->Calls().size(), 2U);
    EXPECT_EQ(sink->Calls()[1].second, 3U);
}

TEST(ReporterTest, ZeroOccurrencesCountAsOne) {
    Reporter reporter;
    auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);

    reporter.Submit(MissingAsset(), 0);
    reporter.FlushRepeats();

    EXPECT_EQ(sink->Calls().size(), 1U);
}

TEST(ReporterTest, TreatsSameMessageFromDifferentSourcesAsDifferentReports) {
    Reporter reporter;
    const auto sink = std::make_shared<RecordingSink>();
    reporter.AddSink(sink);
    Report other_source = MissingAsset();
    other_source.source = "truck.xoma";

    reporter.Submit(MissingAsset());
    reporter.Submit(other_source);

    EXPECT_EQ(sink->Calls().size(), 2U);
}

TEST(ReporterTest, RejectsNullSink) {
    Reporter reporter;
    EXPECT_THROW(reporter.AddSink(nullptr), std::invalid_argument);
}

TEST(ReporterTest, AllowsSinkToSubmitWhileReceiving) {
    Reporter reporter;
    reporter.AddSink(std::make_shared<ForwardingSink>(reporter));
    const auto recording = std::make_shared<RecordingSink>();
    reporter.AddSink(recording);

    reporter.Submit(MissingAsset());

    EXPECT_EQ(recording->Calls().size(), 2U);
}

TEST(SeverityTest, HasDisplayNames) {
    EXPECT_EQ(ToString(Severity::kInfo), "Info");
    EXPECT_EQ(ToString(Severity::kWarning), "Warning");
    EXPECT_EQ(ToString(Severity::kError), "Error");
}

// An error category whose messages end like Windows' system messages, with a period and a line break.
class WindowsLikeCategory : public std::error_category {
   public:
    [[nodiscard]] const char* name() const noexcept override { return "windows-like"; }

    [[nodiscard]] std::string message(const int condition) const override { return condition == 0 ? "Access is denied.\r\n" : "..."; }
};

TEST(ErrorTextTest, DropsTheFinalPeriodAndLineBreak) {
    const WindowsLikeCategory category;
    EXPECT_EQ(ErrorText(std::error_code(0, category)), "Access is denied");
    EXPECT_EQ(ErrorText(std::error_code(1, category)), "");
    // The platform's own message.
    const std::string system = ErrorText(std::make_error_code(std::errc::permission_denied));
    ASSERT_FALSE(system.empty());
    EXPECT_NE(system.back(), '.');
}

}  // namespace
}  // namespace vecosim::report
