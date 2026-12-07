// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Reads a local collection of SSD files written by other tools (e.g. OpenMCx systems), if the environment variable
// VECOSIM_SSD_CORPUS names its folder; skipped otherwise. The files are not part of the repository. Every file either
// fails with Errors (printed) or round-trips: written, it reads back to an equal document including the content of other
// tools, every element and attribute of the original is present, and writing again is byte-identical.

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include "foreign_content_check.h"
#include "ssd_test_support.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"

namespace vecosim::ssp {
namespace {

TEST(SsdCorpusTest, ReadsEveryFileWithHintsAndWritesItStably) {
    const char* corpus = std::getenv("VECOSIM_SSD_CORPUS");  // NOLINT(concurrency-mt-unsafe): read once, before any thread starts.
    if (corpus == nullptr || *corpus == '\0') {
        GTEST_SKIP() << "Set VECOSIM_SSD_CORPUS to a folder with SSD files to run this test.";
    }
    std::size_t clean = 0;
    std::size_t with_warnings = 0;
    std::size_t with_errors = 0;
    std::map<std::string, std::size_t> messages;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(corpus)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".ssd") {
            continue;
        }
        const std::string directory = SsdDirectory(entry.path());
        const SsdReadResult result = ParseSsd(test::ReadText(entry.path()), directory, entry.path().u8string());
        EXPECT_TRUE(test::AllComplete(result.reports)) << entry.path();
        for (const report::Report& item : result.reports) {
            ++messages[std::string(report::ToString(item.severity)) + ": " + item.message.substr(0, item.message.find(" \""))];
        }
        if (!result.document) {
            ++with_errors;
            std::cout << "Errors in " << entry.path().u8string() << ":\n";
            for (const report::Report& item : result.reports) {
                std::cout << "  " << report::ToString(item.severity) << ": " << item.message << "\n";
            }
            continue;
        }
        if (test::CountReports(result.reports, report::Severity::kWarning) > 0) {
            ++with_warnings;
        } else {
            ++clean;
        }
        // Writing is stable: the written file reads back to the same document and is written again unchanged;
        // nothing of the original is lost.
        const std::string written = FormatSsd(*result.document, directory, "corpus");
        const SsdReadResult reread = ParseSsd(written, directory, "corpus");
        ASSERT_TRUE(reread.document) << entry.path();
        for (const report::Report& item : reread.reports) {
            // Ignored connectors and configuration connections are kept, so their Warnings come again.
            EXPECT_NE(item.severity, report::Severity::kError) << entry.path() << ": " << item.message;
        }
        EXPECT_TRUE(*reread.document == *result.document) << entry.path();
        EXPECT_EQ(FormatSsd(*reread.document, directory, "corpus"), written) << entry.path();
        for (const std::string& missing : test::MissingContent(test::ReadText(entry.path()), written)) {
            ADD_FAILURE() << entry.path() << ": missing after writing: " << missing;
        }
    }
    std::cout << "SSD corpus: " << clean << " clean, " << with_warnings << " with warnings, " << with_errors << " with errors\n";
    for (const auto& [message, count] : messages) {
        std::cout << "  " << count << " x " << message << "\n";
    }
    EXPECT_GT(clean + with_warnings + with_errors, 0U);
}

}  // namespace
}  // namespace vecosim::ssp
