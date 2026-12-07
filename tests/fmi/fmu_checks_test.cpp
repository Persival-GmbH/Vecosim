// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_checks.h"

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fmi_test_support.h"
#include "support/temp_directory.h"

namespace vecosim::fmi {
namespace {

using test::CollectingReporter;
using test::MinimalModelDescription;
using test::ReadTestFile;
using test::ZipBuilder;

constexpr const char* kSource = "model.fmu";
constexpr osi::OsiVersion kBuiltIn {3, 8, 0};

std::size_t CountOf(const std::vector<report::Report>& reports, const report::Severity severity) {
    return static_cast<std::size_t>(std::count_if(reports.begin(), reports.end(), [severity](const report::Report& report) { return report.severity == severity; }));
}

bool Mentions(const std::vector<report::Report>& reports, const report::Severity severity, const std::string& text) {
    return std::any_of(reports.begin(), reports.end(),
                       [&](const report::Report& report) { return report.severity == severity && report.source == kSource && report.message.find(text) != std::string::npos; });
}

std::vector<report::Report> Check(const std::string& xml, const osi::OsiVersion& built_in = kBuiltIn) {
    CollectingReporter collecting;
    const ModelDescription description = ParseModelDescription(xml, kSource);
    return CheckOsmpFmu(description, FindOsmpPorts(description, collecting.reporter, kSource), kSource, built_in);
}

std::string WithOsiVersion(const std::string& osi_version) {
    std::string xml = ReadTestFile("osmp_dummy_source.xml");
    const std::string annotation = R"(osi-version="3.8.0")";
    xml.replace(xml.find(annotation), annotation.size(), "osi-version=\"" + osi_version + "\"");
    return xml;
}

TEST(CheckOsmpFmuTest, AcceptsTheDummySourceAndSensor) {
    EXPECT_TRUE(Check(ReadTestFile("osmp_dummy_source.xml")).empty());
    EXPECT_TRUE(Check(ReadTestFile("osmp_dummy_sensor.xml")).empty());
}

TEST(CheckOsmpFmuTest, AcceptsEsminiWithAnOlderOsiVersionAsInfo) {
    const auto reports = Check(ReadTestFile("esmini.xml"), osi::OsiVersion {3, 9, 0});

    EXPECT_EQ(CountOf(reports, report::Severity::kError), 0U);
    EXPECT_TRUE(Mentions(reports, report::Severity::kInfo, "3.8.0"));
}

// an FMU without OSMP inputs or outputs cannot be a node of a system.
TEST(CheckOsmpFmuTest, RejectsFmusWithoutOsmpPorts) {
    const auto reports = Check(ReadTestFile("no_osmp.xml"));

    EXPECT_TRUE(Mentions(reports, report::Severity::kError, "no OSMP input or output"));
    EXPECT_TRUE(Mentions(reports, report::Severity::kInfo, "net.pmsf.osmp"));
}

TEST(CheckOsmpFmuTest, ConfigurationPortsAloneAreNotEnough) {
    const auto reports = Check(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><CoSimulation modelIdentifier="M"/><ModelVariables>
        <ScalarVariable name="OSMPSensorViewInConfigRequest.base.lo" valueReference="0" causality="calculatedParameter" variability="fixed"><Integer/></ScalarVariable>
        <ScalarVariable name="OSMPSensorViewInConfigRequest.base.hi" valueReference="1" causality="calculatedParameter" variability="fixed"><Integer/></ScalarVariable>
        <ScalarVariable name="OSMPSensorViewInConfigRequest.size" valueReference="2" causality="calculatedParameter" variability="fixed"><Integer/></ScalarVariable>
        </ModelVariables></fmiModelDescription>)");

    EXPECT_TRUE(Mentions(reports, report::Severity::kError, "no OSMP input or output"));
    EXPECT_TRUE(Mentions(reports, report::Severity::kWarning, "has no OSMPSensorViewInConfig"));
}

TEST(CheckOsmpFmuTest, RejectsFmusWithoutCoSimulation) {
    std::string xml = MinimalModelDescription();
    xml.replace(xml.find("CoSimulation"), std::string("CoSimulation").size(), "ModelExchange");

    EXPECT_TRUE(Mentions(Check(xml), report::Severity::kError, "does not support Co-Simulation"));
}

TEST(CheckOsmpFmuTest, WarnsAboutFmusThatNeedATool) {
    std::string xml = MinimalModelDescription();
    xml.replace(xml.find("modelIdentifier"), 0, "needsExecutionTool=\"true\" ");

    EXPECT_TRUE(Mentions(Check(xml), report::Severity::kWarning, "external tool"));
}

TEST(CheckOsmpFmuTest, ChecksTheOsiVersion) {
    EXPECT_TRUE(Mentions(Check(WithOsiVersion("3.5.0")), report::Severity::kInfo, "3.5.0"));
    EXPECT_TRUE(Mentions(Check(WithOsiVersion("3.9.1")), report::Severity::kWarning, "3.9.1"));
    EXPECT_TRUE(Mentions(Check(WithOsiVersion("4.0.0")), report::Severity::kError, "4.0.0"));
    EXPECT_TRUE(Mentions(Check(WithOsiVersion("three")), report::Severity::kWarning, "invalid OSI version"));
}

TEST(CheckOsmpFmuTest, TakesTheOsiVersionFromThePortsWithoutAnnotation) {
    // MinimalModelDescription() has neither annotations nor MIME types: nothing to check.
    EXPECT_EQ(CountOf(Check(MinimalModelDescription()), report::Severity::kInfo), 1U);

    std::string xml = ReadTestFile("osmp_dummy_source.xml");
    const std::string annotation = R"( osi-version="3.8.0")";
    xml.erase(xml.find(annotation), annotation.size());
    EXPECT_TRUE(Mentions(Check(xml, osi::OsiVersion {3, 9, 0}), report::Severity::kInfo, "3.8.0"));
}

TEST(ParseOsiVersionTest, ReadsMajorMinorAndPatch) {
    const auto version = ParseOsiVersion("3.8.1");
    ASSERT_TRUE(version);
    EXPECT_EQ(version->major, 3U);
    EXPECT_EQ(version->minor, 8U);
    EXPECT_EQ(version->patch, 1U);
    EXPECT_TRUE(ParseOsiVersion("3.8"));
    EXPECT_FALSE(ParseOsiVersion("3"));
    EXPECT_FALSE(ParseOsiVersion("3.8.0.1"));
    EXPECT_FALSE(ParseOsiVersion("3.8."));
    EXPECT_FALSE(ParseOsiVersion("v3.8.0"));
    EXPECT_FALSE(ParseOsiVersion(""));
}

class CheckBinaryTest : public ::testing::Test {
   protected:
    FmuArchive Extract(const ZipBuilder& builder) {
        const auto fmu = temp_.Path() / "model.fmu";
        builder.WriteTo(fmu);
        return FmuArchive::Extract(fmu, temp_.Path() / "unpacked");
    }

    vecosim::test::TempDirectory temp_;
};

TEST_F(CheckBinaryTest, FindsTheBinaryOfThePlatform) {
    const FmuArchive archive = Extract(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("binaries/linux64/Minimal.so", "binary"));
    const ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());

    EXPECT_FALSE(CheckBinary(archive, description, Platform::kLinux64));

    const auto report = CheckBinary(archive, description, Platform::kWin64);
    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kError);
    EXPECT_EQ(report->source, archive.Source());
    EXPECT_NE(report->message.find("binaries/win64/Minimal.dll"), std::string::npos) << report->message;
    EXPECT_NE(report->hint.find("linux64"), std::string::npos) << report->hint;
}

TEST_F(CheckBinaryTest, ReportsFmusWithoutBinaries) {
    const FmuArchive archive = Extract(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("sources/model.c", "int x;"));
    const ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());

    const auto report = CheckBinary(archive, description);

    ASSERT_TRUE(report);
    EXPECT_NE(report->hint.find("no binaries"), std::string::npos) << report->hint;
}

TEST_F(CheckBinaryTest, ReportsInvalidModelIdentifiers) {
    const FmuArchive archive = Extract(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription("../evil")));
    const ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());

    const auto report = CheckBinary(archive, description);

    ASSERT_TRUE(report);
    EXPECT_NE(report->message.find("cannot be used as a file name"), std::string::npos);
}

}  // namespace
}  // namespace vecosim::fmi
