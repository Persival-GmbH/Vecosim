// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_problems.h"

#include <map>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::assets {
namespace {

std::size_t Count(const std::string& text, const std::string& part) {
    std::size_t count = 0;
    for (auto position = text.find(part); position != std::string::npos; position = text.find(part, position + part.size())) {
        ++count;
    }
    return count;
}

TEST(OpenMaterialProblemCollectorTest, NothingToSummarizeWithoutProblems) {
    OpenMaterialProblemCollector collector;

    EXPECT_TRUE(collector.TakeSummaries({}).empty());
}

TEST(OpenMaterialProblemCollectorTest, SummarizesEachKind) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/b.xomp", "The file is not valid JSON.");
    collector.Add(OpenMaterialProblem::kInvalidAssetFile, "/models/car.xoma", "The file violates the schema.");
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "The file does not exist.");

    const auto summaries = collector.TakeSummaries({});

    ASSERT_EQ(summaries.size(), 2U);
    EXPECT_EQ(summaries[0].severity, report::Severity::kError);
    EXPECT_NE(summaries[0].message.find(".xoma"), std::string::npos);
    EXPECT_NE(summaries[0].message.find("- /models/car.xoma: The file violates the schema."), std::string::npos) << summaries[0].message;
    EXPECT_EQ(summaries[1].severity, report::Severity::kWarning);
    EXPECT_EQ(summaries[1].source, "OpenMATERIAL 3D");
    EXPECT_FALSE(summaries[1].hint.empty());
    // Sorted by file.
    EXPECT_LT(summaries[1].message.find("/models/a.xomp"), summaries[1].message.find("/models/b.xomp")) << summaries[1].message;

    // Nothing new, nothing to report.
    EXPECT_TRUE(collector.TakeSummaries({}).empty());
    // A kind that was not summarized yet is introduced as usual.
    collector.Add(OpenMaterialProblem::kInvalidMaterialMappingFile, "/models/car.xomm", "The file does not exist.");
    const auto later = collector.TakeSummaries({});
    ASSERT_EQ(later.size(), 1U);
    EXPECT_EQ(later[0].severity, report::Severity::kWarning);
    EXPECT_EQ(later[0].message.rfind("The following material mapping files (.xomm)", 0), 0U) << later[0].message;
}

TEST(OpenMaterialProblemCollectorTest, FollowUpSummaryListsOnlyNewFiles) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "reason a");
    ASSERT_EQ(collector.TakeSummaries({}).size(), 1U);

    // Found when a later frame needed another model; a.xomp is found again and must not be repeated.
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/c.xomp", "reason c");
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "reason a");
    const auto follow_up = collector.TakeSummaries({});

    ASSERT_EQ(follow_up.size(), 1U);
    EXPECT_EQ(follow_up[0].message.rfind("Further material files (.xomp)", 0), 0U) << follow_up[0].message;
    EXPECT_NE(follow_up[0].message.find("/models/c.xomp: reason c"), std::string::npos);
    EXPECT_EQ(follow_up[0].message.find("/models/a.xomp"), std::string::npos) << follow_up[0].message;

    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/c.xomp", "reason c");
    EXPECT_TRUE(collector.TakeSummaries({}).empty()) << "the same file is never reported twice";
}

TEST(OpenMaterialProblemCollectorTest, FollowUpSummaryKeepsTheFileLimit) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidAssetFile, "/models/first.xoma", "reason");
    collector.TakeSummaries({});
    for (int i = 0; i < 12; ++i) {
        collector.Add(OpenMaterialProblem::kInvalidAssetFile, "/models/later_" + std::to_string(i) + ".xoma", "reason");
    }

    const auto follow_up = collector.TakeSummaries({});

    ASSERT_EQ(follow_up.size(), 1U);
    EXPECT_EQ(Count(follow_up[0].message, "\n- /models/"), OpenMaterialProblemCollector::kMaxListedFiles);
    EXPECT_NE(follow_up[0].message.find("and 2 more"), std::string::npos) << follow_up[0].message;
}

TEST(OpenMaterialProblemCollectorTest, ListsEachFileOnceWithItsFirstReason) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "first");
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "second");

    const auto summaries = collector.TakeSummaries({});

    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_EQ(Count(summaries[0].message, "/models/a.xomp"), 1U);
    EXPECT_NE(summaries[0].message.find("first"), std::string::npos);
    EXPECT_EQ(summaries[0].message.find("second"), std::string::npos);
}

TEST(OpenMaterialProblemCollectorTest, ListsAtMostTenFiles) {
    std::map<std::string, std::string> files;
    for (int i = 0; i < 13; ++i) {
        files.emplace("/models/file_" + std::string(i < 10 ? "0" : "") + std::to_string(i) + ".xoma", "reason");
    }

    const auto summary = OpenMaterialProblemCollector::Summarize(OpenMaterialProblem::kInvalidAssetFile, files);

    EXPECT_EQ(Count(summary.message, "\n- /models/"), OpenMaterialProblemCollector::kMaxListedFiles);
    EXPECT_NE(summary.message.find("file_09.xoma"), std::string::npos);
    EXPECT_EQ(summary.message.find("file_10.xoma"), std::string::npos);
    EXPECT_NE(summary.message.find("and 3 more"), std::string::npos) << summary.message;
}

TEST(OpenMaterialProblemCollectorTest, TenFilesNeedNoEllipsis) {
    std::map<std::string, std::string> files;
    for (int i = 0; i < 10; ++i) {
        files.emplace("/models/file_" + std::to_string(i) + ".xomm", "reason");
    }

    const auto summary = OpenMaterialProblemCollector::Summarize(OpenMaterialProblem::kInvalidMaterialMappingFile, files);

    EXPECT_EQ(summary.message.find("more"), std::string::npos) << summary.message;
}

TEST(OpenMaterialProblemCollectorTest, SummarizingNoFilesIsAnError) {
    EXPECT_THROW(OpenMaterialProblemCollector::Summarize(OpenMaterialProblem::kInvalidAssetFile, {}), std::invalid_argument);
}

TEST(OpenMaterialProblemCollectorTest, UnknownVersionsAreANotice) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kUnknownMaterialVersion, "/models/a.xomp", "OpenMATERIAL 3D 99.0.0");

    const auto summaries = collector.TakeSummaries({});

    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_EQ(summaries[0].severity, report::Severity::kInfo);
    EXPECT_NE(summaries[0].message.find("they are used, read with the rules of OpenMATERIAL 3D 1.1.0"), std::string::npos) << summaries[0].message;
    EXPECT_NE(summaries[0].hint.find("1.0.0, 1.1.0"), std::string::npos) << summaries[0].hint;
}

TEST(OpenMaterialProblemCollectorTest, UnknownVersionsOfEachKindOfFileAreSummarizedSeparately) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kUnknownAssetVersion, "/models/car.xoma", "OpenMATERIAL 3D 1.2.0");
    collector.Add(OpenMaterialProblem::kUnknownMaterialMappingVersion, "/models/car.xomm", "OpenMATERIAL 3D 1.2.0");
    collector.Add(OpenMaterialProblem::kUnknownMaterialVersion, "/models/paint.xomp", "OpenMATERIAL 3D 1.2.0");

    const auto summaries = collector.TakeSummaries({});

    ASSERT_EQ(summaries.size(), 3U);
    EXPECT_EQ(summaries[0].message.rfind("The following asset files (.xoma) state an OpenMATERIAL 3D version that Vecosim does not know", 0), 0U) << summaries[0].message;
    EXPECT_EQ(summaries[1].message.rfind("The following material mapping files (.xomm) state", 0), 0U) << summaries[1].message;
    EXPECT_EQ(summaries[2].message.rfind("The following material files (.xomp) state", 0), 0U) << summaries[2].message;
    for (const auto& summary : summaries) {
        EXPECT_EQ(summary.severity, report::Severity::kInfo);
    }
}

TEST(OpenMaterialProblemCollectorTest, UnknownVersionReasonNamesTheVersionAndTheSchemaViolation) {
    EXPECT_EQ(UnknownVersionReason({"1.2.0", ""}), "OpenMATERIAL 3D 1.2.0");
    EXPECT_EQ(UnknownVersionReason({"2.0.0", "/metadata: required property 'objectClass' not found in object"}),
              "OpenMATERIAL 3D 2.0.0; not valid by the 1.1.0 schema: /metadata: required property 'objectClass' not found in object");
}

TEST(OpenMaterialProblemCollectorTest, DisabledKindsWaitUntilEnabled) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidAssetFile, "/models/car.xoma", "reason");
    collector.Add(OpenMaterialProblem::kInvalidMaterialMappingFile, "/models/car.xomm", "reason");
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "reason");
    collector.Add(OpenMaterialProblem::kUnknownMaterialVersion, "/models/b.xomp", "reason");
    OpenMaterialReportFilter filter;
    filter.asset_files = false;
    filter.material_files = false;

    const auto summaries = collector.TakeSummaries(filter);

    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_NE(summaries[0].message.find(".xomm"), std::string::npos);
    EXPECT_TRUE(collector.TakeSummaries(filter).empty()) << "still switched off";

    // Switched on again: the kept files are reported, as a first summary of their kinds.
    const auto enabled = collector.TakeSummaries({});
    ASSERT_EQ(enabled.size(), 3U);
    EXPECT_NE(enabled[0].message.find("/models/car.xoma"), std::string::npos);
    EXPECT_EQ(enabled[0].message.rfind("The following", 0), 0U);
    EXPECT_NE(enabled[1].message.find("/models/a.xomp"), std::string::npos);
    EXPECT_NE(enabled[2].message.find("/models/b.xomp"), std::string::npos);
    EXPECT_TRUE(collector.TakeSummaries({}).empty());
}

TEST(OpenMaterialProblemCollectorTest, FilterMapsEveryKind) {
    OpenMaterialReportFilter filter;
    filter.material_files = false;

    EXPECT_TRUE(filter.Allows(OpenMaterialProblem::kInvalidAssetFile));
    EXPECT_TRUE(filter.Allows(OpenMaterialProblem::kUnknownAssetVersion));
    EXPECT_TRUE(filter.Allows(OpenMaterialProblem::kInvalidMaterialMappingFile));
    EXPECT_TRUE(filter.Allows(OpenMaterialProblem::kUnknownMaterialMappingVersion));
    EXPECT_FALSE(filter.Allows(OpenMaterialProblem::kInvalidMaterialFile));
    EXPECT_FALSE(filter.Allows(OpenMaterialProblem::kUnknownMaterialVersion));

    filter = {};
    filter.asset_files = false;
    filter.material_mapping_files = false;
    EXPECT_FALSE(filter.Allows(OpenMaterialProblem::kUnknownAssetVersion));
    EXPECT_FALSE(filter.Allows(OpenMaterialProblem::kUnknownMaterialMappingVersion));
    EXPECT_TRUE(filter.Allows(OpenMaterialProblem::kUnknownMaterialVersion));
}

TEST(OpenMaterialProblemCollectorTest, AddingFromManyThreads) {
    OpenMaterialProblemCollector collector;
    constexpr int kThreads = 8;
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int thread = 0; thread < kThreads; ++thread) {
        threads.emplace_back([&collector, thread] {
            for (int i = 0; i < 50; ++i) {
                collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/" + std::to_string(thread * 50 + i) + ".xomp", "reason");
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    const auto summaries = collector.TakeSummaries({});

    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_NE(summaries[0].message.find("and 390 more"), std::string::npos);
}

TEST(OpenMaterialProblemCollectorTest, ForgottenFilesAreReportedAgainAsAFirstSummary) {
    OpenMaterialProblemCollector collector;
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "reason a");
    const auto first = collector.TakeSummaries({});
    ASSERT_EQ(first.size(), 1U);
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/b.xomp", "reason b");  // pending, not reported yet

    collector.ForgetReported();  // a new session
    collector.Add(OpenMaterialProblem::kInvalidMaterialFile, "/models/a.xomp", "reason a");
    const auto again = collector.TakeSummaries({});

    ASSERT_EQ(again.size(), 1U);
    EXPECT_NE(again[0].message.rfind("Further", 0), 0U) << "a first summary, not a follow-up: " << again[0].message;
    EXPECT_NE(again[0].message.find("/models/a.xomp: reason a"), std::string::npos);
    EXPECT_NE(again[0].message.find("/models/b.xomp: reason b"), std::string::npos) << "pending files stay";
}

}  // namespace
}  // namespace vecosim::assets
