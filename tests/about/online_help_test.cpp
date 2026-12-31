// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/online_help.h"

#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include "version.h"

namespace vecosim::about {
namespace {

TEST(OnlineHelpTest, AReleaseLinksToItsMinorVersion) {
    EXPECT_EQ(DocumentationVersion("1.0.0", true), "1.0");
    EXPECT_EQ(DocumentationVersion("1.0.3", true), "1.0");
    EXPECT_EQ(DocumentationVersion("12.34.56", true), "12.34");
}

TEST(OnlineHelpTest, ADevelopmentBuildLinksToTheDevDocumentation) {
    // A build from main after the release 1.0.0 still has the version 1.0.0.
    EXPECT_EQ(DocumentationVersion("1.0.0", false), "dev");
}

TEST(OnlineHelpTest, AnUnexpectedVersionLinksToTheLatestRelease) {
    for (const char* version : {"", "1", "1.0", "1.0.0.0", "1..0", ".1.0", "1.0.", "1.0.0-rc.1", "v1.0.0", "a.b.c"}) {
        EXPECT_EQ(DocumentationVersion(version, true), "latest") << version;
        EXPECT_EQ(DocumentationVersion(version, false), "latest") << version;
    }
}

TEST(OnlineHelpTest, BuildsTheAddressesOfThePages) {
    EXPECT_EQ(DocumentationUrl("1.0", DocumentationPage::kQuickStart), "https://persival-gmbh.github.io/Vecosim/vecosim/1.0/first-run.html");
    EXPECT_EQ(DocumentationUrl("1.0", DocumentationPage::kUserManual), "https://persival-gmbh.github.io/Vecosim/vecosim/1.0/index.html");
    EXPECT_EQ(DocumentationUrl("dev", DocumentationPage::kKeyboardShortcuts), "https://persival-gmbh.github.io/Vecosim/vecosim/dev/keyboard-shortcuts.html");
    EXPECT_EQ(DocumentationUrl("latest", DocumentationPage::kUserManual), "https://persival-gmbh.github.io/Vecosim/vecosim/latest/index.html");
}

TEST(OnlineHelpTest, TheRunningVersionLinksToItsDocumentation) {
    EXPECT_EQ(DocumentationUrl(DocumentationPage::kUserManual), DocumentationUrl(DocumentationVersion(kVersion, kReleaseBuild), DocumentationPage::kUserManual));
}

TEST(OnlineHelpTest, TheLinkedPagesExistInTheDocumentation) {
    // A renamed page would break the links of the Help menu.
    const std::filesystem::path pages = std::filesystem::u8path(VECOSIM_SOURCE_DIR) / "docs" / "modules" / "ROOT" / "pages";
    for (const auto page : {DocumentationPage::kQuickStart, DocumentationPage::kUserManual, DocumentationPage::kKeyboardShortcuts}) {
        const std::string url = DocumentationUrl("dev", page);
        const std::string html = url.substr(url.rfind('/') + 1);
        const std::string adoc = html.substr(0, html.size() - std::string(".html").size()) + ".adoc";
        EXPECT_TRUE(std::filesystem::is_regular_file(pages / adoc)) << adoc;
    }
}

TEST(OnlineHelpTest, ReportsProblemsInTheIssueTracker) { EXPECT_EQ(kReportProblemUrl, "https://github.com/Persival-GmbH/Vecosim/issues/new/choose"); }

}  // namespace
}  // namespace vecosim::about
