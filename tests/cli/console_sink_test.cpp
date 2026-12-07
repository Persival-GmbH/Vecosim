// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/console_sink.h"

#include <sstream>

#include <gtest/gtest.h>

namespace vecosim::cli {
namespace {

TEST(ConsoleSinkTest, ErrorsGoToStderrEverythingElseToStdout) {
    std::ostringstream out;
    std::ostringstream err;
    ConsoleSink sink(out, err, report::Severity::kInfo);

    sink.OnReport({report::Severity::kInfo, "source", "starts", ""}, 1);
    sink.OnReport({report::Severity::kWarning, "sensor", "is odd", "Look at it."}, 1);
    sink.OnReport({report::Severity::kError, "sensor", "fails", "Fix it."}, 1);

    EXPECT_EQ(out.str(), "[Info] source: starts\n[Warning] sensor: is odd Hint: Look at it.\n");
    EXPECT_EQ(err.str(), "[Error] sensor: fails Hint: Fix it.\n");
}

TEST(ConsoleSinkTest, PrintsRepeatSummaries) {
    std::ostringstream out;
    std::ostringstream err;
    ConsoleSink sink(out, err, report::Severity::kInfo);

    sink.OnReport({report::Severity::kWarning, "sensor", "is odd", ""}, 3);

    EXPECT_EQ(out.str(), "[Warning] sensor: is odd (occurred 3 times)\n");
}

TEST(ConsoleSinkTest, QuietShowsErrorsOnly) {
    std::ostringstream out;
    std::ostringstream err;
    ConsoleSink sink(out, err, report::Severity::kError);

    sink.OnReport({report::Severity::kInfo, "source", "starts", ""}, 1);
    sink.OnReport({report::Severity::kWarning, "sensor", "is odd", ""}, 1);
    sink.OnReport({report::Severity::kError, "sensor", "fails", "Fix it."}, 1);

    EXPECT_TRUE(out.str().empty());
    EXPECT_EQ(err.str(), "[Error] sensor: fails Hint: Fix it.\n");
}

}  // namespace
}  // namespace vecosim::cli
