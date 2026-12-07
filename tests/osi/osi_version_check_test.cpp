// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/osi_version_check.h"

#include <gtest/gtest.h>

namespace vecosim::osi {
namespace {

constexpr OsiVersion kBuiltIn {3, 8, 0};

osi3::InterfaceVersion Version(const std::uint32_t major, const std::uint32_t minor, const std::uint32_t patch) {
    osi3::InterfaceVersion version;
    version.set_version_major(major);
    version.set_version_minor(minor);
    version.set_version_patch(patch);
    return version;
}

TEST(OsiVersionCheckTest, BuiltInVersionIsOsi3) {
    const OsiVersion version = BuiltInOsiVersion();

    EXPECT_EQ(version.major, 3U);
    EXPECT_GE(version.minor, 8U);
}

TEST(OsiVersionCheckTest, AcceptsSameMinorVersion) {
    EXPECT_FALSE(CheckInterfaceVersion(Version(3, 8, 0), kBuiltIn, "stream"));
    EXPECT_FALSE(CheckInterfaceVersion(Version(3, 8, 2), kBuiltIn, "stream"));
}

TEST(OsiVersionCheckTest, ReportsOlderMinorVersionAsInfo) {
    const auto report = CheckInterfaceVersion(Version(3, 5, 0), kBuiltIn, "esmini");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kInfo);
    EXPECT_EQ(report->source, "esmini");
    EXPECT_NE(report->message.find("3.5.0"), std::string::npos);
}

TEST(OsiVersionCheckTest, ReportsNewerMinorVersionAsWarning) {
    const auto report = CheckInterfaceVersion(Version(3, 9, 0), kBuiltIn, "stream");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kWarning);
}

TEST(OsiVersionCheckTest, ReportsDifferentMajorVersionAsError) {
    const auto report = CheckInterfaceVersion(Version(4, 0, 0), kBuiltIn, "stream");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kError);
}

TEST(OsiVersionCheckTest, ReportsMissingVersionAsWarning) {
    const auto report = CheckInterfaceVersion(osi3::InterfaceVersion(), kBuiltIn, "stream");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kWarning);
    EXPECT_FALSE(report->hint.empty());
}

TEST(OsiVersionCheckTest, NamesTheSubjectInTheMessage) {
    EXPECT_EQ(CheckInterfaceVersion(Version(3, 5, 0), kBuiltIn, "stream")->message.rfind("The stream uses", 0), 0U);
    EXPECT_EQ(CheckInterfaceVersion(Version(3, 5, 0), kBuiltIn, "esmini.fmu", "The FMU")->message.rfind("The FMU uses", 0), 0U);
}

}  // namespace
}  // namespace vecosim::osi
