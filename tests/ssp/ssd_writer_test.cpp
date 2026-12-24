// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_writer.h"

#include <filesystem>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "ssd_test_support.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_system.h"
#include "support/collecting_reporter.h"

namespace vecosim::ssp {
namespace {

using testing::HasSubstr;
using testing::Not;

SsdDocument ReadDocument(const std::string& xml, const std::string_view directory) {
    SsdReadResult result = ParseSsd(xml, directory, "test.ssd");
    EXPECT_TRUE(result.document) << (result.reports.empty() ? "" : result.reports.front().message);
    return result.document.value_or(SsdDocument {});
}

/// A temporary folder that is removed at the end of the test.
class SsdWriterFileTest : public testing::Test {
   protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() / ("vecosim_ssd_writer_test_" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
        std::filesystem::remove_all(directory_);
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override { std::filesystem::remove_all(directory_); }

    std::filesystem::path directory_;
};

class SsdGoldenFileTest : public testing::TestWithParam<const char*> {};

TEST_P(SsdGoldenFileTest, WritesAnUnchangedSystemByteForByte) {
    const std::string golden = test::WithoutHeaderComments(test::ReadText(test::SsdDataDirectory() / GetParam()));
    const SsdDocument document = ReadDocument(golden, "/project/systems");
    EXPECT_EQ(FormatSsd(document, "/project/systems", "test.ssd"), golden);
}

TEST_P(SsdGoldenFileTest, KeepsTheFileWhenSavedToItsFolder) {
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "vecosim_ssd_golden_test";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const std::filesystem::path golden_file = directory / "golden.ssd";
    std::filesystem::copy_file(test::SsdDataDirectory() / GetParam(), golden_file);
    test::CollectingReporter collecting;
    const SsdDocument document = ReadSsdDocument(golden_file, collecting.reporter);
    const std::filesystem::path copy = directory / "copy.ssd";
    WriteSsdDocument(document, copy);
    EXPECT_EQ(test::ReadText(copy), test::WithoutHeaderComments(test::ReadText(golden_file)));
    EXPECT_FALSE(std::filesystem::exists(directory / "copy.ssd.tmp"));
    std::filesystem::remove_all(directory);
}

INSTANTIATE_TEST_SUITE_P(GoldenFiles, SsdGoldenFileTest, testing::Values("dummy_sensor.ssd", "systems/all_features.ssd"));

TEST(SsdWriterTest, WritesPathsRelativeToTheNewFolder) {
    const std::string golden = test::WithoutHeaderComments(test::ReadText(test::SsdDataDirectory() / "systems" / "all_features.ssd"));
    const SsdDocument document = ReadDocument(golden, "/project/systems");
    // Saved one folder up: every path gains the subfolder.
    const std::string moved_up = FormatSsd(document, "/project", "test.ssd");
    EXPECT_THAT(moved_up, HasSubstr("source=\"fmus/esmini.fmu\""));
    EXPECT_THAT(moved_up, HasSubstr("source=\"systems/fmus/sub folder/driver.fmu\""));
    EXPECT_THAT(moved_up, HasSubstr("source=\"../shared/OSMPDummySensor.fmu\""));
    EXPECT_THAT(moved_up, HasSubstr("<ssv:String value=\"scenarios/cut in.xosc\"/>"));
    EXPECT_THAT(moved_up, HasSubstr("<ssv:String value=\"systems\"/>"));
    // Not a path: unchanged.
    EXPECT_THAT(moved_up, HasSubstr("value=\"--osc &quot;a&lt;b&gt;.xosc&quot; &amp; --fixed_timestep 0.05\""));
    // Reading the moved file from its folder gives the same absolute paths.
    const SsdDocument reread = ReadDocument(moved_up, "/project");
    EXPECT_EQ(reread.components[1].source, document.components[1].source);
    EXPECT_EQ(FormatSsd(reread, "/project/systems", "test.ssd"), golden);
}

TEST(SsdWriterTest, WritesWindowsPathsWithForwardSlashes) {
    const std::string golden = test::WithoutHeaderComments(test::ReadText(test::SsdDataDirectory() / "dummy_sensor.ssd"));
    const SsdDocument document = ReadDocument(golden, R"(C:\Users\me\systems)");
    EXPECT_EQ(document.components[0].source, "C:/Users/me/systems/fmus/OSMPDummySource.fmu");
    const std::string written = FormatSsd(document, "c:/Users/me", "test.ssd");
    EXPECT_THAT(written, HasSubstr("source=\"systems/fmus/OSMPDummySource.fmu\""));
    EXPECT_THAT(written, HasSubstr("value=\"systems/output\""));
}

TEST(SsdWriterTest, WritesPathsOutsideTheFolderAbsoluteWhenTheDocumentKeepsThem) {
    SsdDocument document;
    document.absolute_outside_paths = true;
    document.components.push_back(SsdComponent {"a", cosim::NodeKind::kFmu, "D:/fmus/a.fmu", {}, std::nullopt, {}, std::nullopt});
    document.components.push_back(SsdComponent {"b", cosim::NodeKind::kFmu, "C:/systems/fmus/b.fmu", {}, std::nullopt, {}, std::nullopt});
    const std::string written = FormatSsd(document, "C:/systems", "test.ssd");
    EXPECT_THAT(written, HasSubstr("source=\"D:/fmus/a.fmu\""));
    EXPECT_THAT(written, HasSubstr("source=\"fmus/b.fmu\""));
    // Read back, the style is kept.
    const SsdDocument reread = ReadDocument(written, "C:/systems");
    EXPECT_TRUE(reread.absolute_outside_paths);
    EXPECT_EQ(FormatSsd(reread, "C:/systems", "test.ssd"), written);
}

TEST(SsdWriterTest, RejectsPathsOnAnotherDrive) {
    SsdDocument document;
    document.components.push_back(SsdComponent {"a", cosim::NodeKind::kFmu, "D:/fmus/a.fmu", {}, std::nullopt, {}, std::nullopt});
    try {
        FormatSsd(document, "C:/systems", "test.ssd");
        FAIL() << "No exception";
    } catch (const cosim::ConfigurationError& error) {
        EXPECT_THAT(error.Report().message, HasSubstr("D:/fmus/a.fmu"));
        EXPECT_FALSE(error.Report().hint.empty());
    }
    SsdDocument with_path;
    with_path.components.push_back(SsdComponent {"w", cosim::NodeKind::kTraceWriter, "", {}, std::nullopt, {{"output_folder", ParameterType::kString, "//server/x", true}}, {}});
    EXPECT_THROW(FormatSsd(with_path, "C:/systems", "test.ssd"), cosim::ConfigurationError);
}

TEST(SsdWriterTest, KeepsAbsolutePathsOutsideTheFolderOfAHandWrittenFile) {
    std::string xml = test::Ssd(test::Fmu("a", test::Triple("OSMPSensorViewOut", "output")));
    xml.replace(xml.find("a.fmu"), 5, "/project/fmus/a.fmu");
    const SsdReadResult result = ParseSsd(xml, "/project/systems", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_THAT(FormatSsd(*result.document, "/project/systems", "test.ssd"), HasSubstr("source=\"/project/fmus/a.fmu\""));
}

TEST(SsdWriterTest, WritesAnAbsolutePathInsideTheFolderAsRelative) {
    std::string xml = test::Ssd(test::Fmu("a", test::Triple("OSMPSensorViewOut", "output")));
    xml.replace(xml.find("a.fmu"), 5, "/project/systems/fmus/a.fmu");
    const SsdReadResult result = ParseSsd(xml, "/project/systems", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_THAT(FormatSsd(*result.document, "/project/systems", "test.ssd"), HasSubstr("source=\"fmus/a.fmu\""));
}

TEST(SsdWriterTest, WritesAMinimalDocument) {
    SsdDocument document;
    document.name = "empty";
    EXPECT_EQ(FormatSsd(document, "/x", "test.ssd"),
              "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
              "<ssd:SystemStructureDescription version=\"1.0\" name=\"empty\"\n"
              "    xmlns:ssd=\"http://ssp-standard.org/SSP1/SystemStructureDescription\"\n"
              "    xmlns:ssc=\"http://ssp-standard.org/SSP1/SystemStructureCommon\"\n"
              "    xmlns:ssv=\"http://ssp-standard.org/SSP1/SystemStructureParameterValues\"\n"
              "    xmlns:vc=\"http://persival.de/vecosim/ssd/1\">\n"
              "  <ssd:System name=\"empty\">\n"
              "  </ssd:System>\n"
              "</ssd:SystemStructureDescription>\n");
    document.experiment.stop_time = "2.5";
    EXPECT_THAT(FormatSsd(document, "/x", "test.ssd"), HasSubstr("  <ssd:DefaultExperiment stopTime=\"2.5\"/>\n"));
}

TEST(SsdWriterTest, WritesThePacingModeWithTheEndType) {
    // the pacing mode is stored in Vecosim's experiment annotation and read back.
    SsdDocument document;
    document.experiment.end_type = cosim::EndType::kEndTime;
    document.experiment.pacing = cosim::PacingMode::kUnlimited;
    const std::string written = FormatSsd(document, "/x", "test.ssd");
    EXPECT_THAT(written, HasSubstr("<vc:Experiment endType=\"end-time\" pacing=\"unlimited\"/>"));
    const SsdReadResult result = ParseSsd(written, "/x", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->experiment, document.experiment);
    EXPECT_EQ(FormatSsd(*result.document, "/x", "test.ssd"), written);
}

TEST(SsdWriterTest, WritesThePacingModeAlone) {
    SsdDocument document;
    document.experiment.pacing = cosim::PacingMode::kRealTimeLimited;
    const std::string written = FormatSsd(document, "/x", "test.ssd");
    EXPECT_THAT(written, HasSubstr("<vc:Experiment pacing=\"real-time-limited\"/>"));
    const SsdReadResult result = ParseSsd(written, "/x", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->experiment.pacing, cosim::PacingMode::kRealTimeLimited);
    EXPECT_FALSE(result.document->experiment.end_type);
}

TEST(SsdWriterTest, WritesTheExecutionModeAndRoundTripsIt) {
    for (const cosim::ExecutionMode execution : {cosim::ExecutionMode::kSequential, cosim::ExecutionMode::kParallel}) {
        SsdDocument document;
        document.experiment.pacing = cosim::PacingMode::kUnlimited;
        document.experiment.execution = execution;
        const std::string written = FormatSsd(document, "/x", "test.ssd");
        EXPECT_THAT(written, HasSubstr("<vc:Experiment pacing=\"unlimited\" execution=\"" + std::string(ExecutionText(execution)) + "\"/>"));
        const SsdReadResult result = ParseSsd(written, "/x", "test.ssd");
        ASSERT_TRUE(result.document);
        EXPECT_EQ(result.document->experiment, document.experiment);
        EXPECT_EQ(FormatSsd(*result.document, "/x", "test.ssd"), written);
    }
}

TEST(SsdWriterTest, WritesNoExecutionModeIfNoneIsStored) {
    SsdDocument document;
    document.experiment.end_type = cosim::EndType::kEndTime;
    EXPECT_THAT(FormatSsd(document, "/x", "test.ssd"), Not(HasSubstr("execution=")));
}

TEST(SsdWriterTest, WritesTheExclusionFromParallelExecutionAndRoundTripsIt) {
    SsdDocument document;
    document.name = "system";
    SsdComponent component;
    component.name = "lidar";
    component.source = "/x/lidar.fmu";
    component.exclude_from_parallel = true;
    document.components.push_back(component);
    component.name = "camera";
    component.exclude_from_parallel = false;
    document.components.push_back(component);
    const std::string written = FormatSsd(document, "/x", "test.ssd");
    EXPECT_THAT(written, HasSubstr("<ssc:Annotation type=\"de.persival.vecosim\"><vc:Component excludeFromParallelExecution=\"true\"/></ssc:Annotation>"));
    // Only once: the camera is not excluded and so has no settings at all.
    EXPECT_EQ(written.find("excludeFromParallelExecution"), written.rfind("excludeFromParallelExecution"));
    const SsdReadResult result = ParseSsd(written, "/x", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_EQ(*result.document, document);
    EXPECT_EQ(FormatSsd(*result.document, "/x", "test.ssd"), written);
}

TEST(SsdWriterTest, EscapesLineBreaksAndTabsSoTheyReadBack) {
    SsdDocument document;
    document.name = "a\tb\nc\r";
    const std::string written = FormatSsd(document, "/x", "test.ssd");
    EXPECT_THAT(written, HasSubstr("name=\"a&#9;b&#10;c&#13;\""));
    const SsdReadResult result = ParseSsd(written, "/x", "test.ssd");
    ASSERT_TRUE(result.document);
    EXPECT_EQ(result.document->name, document.name);
}

TEST(SsdWriterTest, WritesTheCommonOpenMcxStepSizePerFmu) {
    const SsdReadResult original = ParseSsd(test::ReadText(test::SsdDataDirectory() / "esmini_example_system_structure.ssd"), "/esmini", "esmini.ssd");
    ASSERT_TRUE(original.document);
    const std::string written = FormatSsd(*original.document, "/esmini", "esmini.ssd");
    EXPECT_THAT(written, HasSubstr(R"(<vc:Component stepSize="0.01"/>)"));
    // The OpenMCx annotation is kept for OpenMCx.
    EXPECT_THAT(written, HasSubstr(R"(<mc:Task stepType="sequential" deltaTime="0.01" endType="first_component"/>)"));
    // Read back, the system is the same, without the Info, as every FMU has its own step size now.
    const SsdReadResult reread = ParseSsd(written, "/esmini", "esmini.ssd");
    ASSERT_TRUE(reread.document);
    EXPECT_TRUE(reread.reports.empty());
    const cosim::SystemModel before = ToSystemModel(*original.document, "esmini.ssd");
    const cosim::SystemModel after = ToSystemModel(*reread.document, "esmini.ssd");
    ASSERT_EQ(after.nodes.size(), before.nodes.size());
    for (std::size_t i = 0; i < before.nodes.size(); ++i) {
        EXPECT_EQ(after.nodes[i].step_size, before.nodes[i].step_size);
        EXPECT_EQ(after.nodes[i].step_size, cosim::Rational(1, 100));
        EXPECT_EQ(after.nodes[i].source, before.nodes[i].source);
    }
    EXPECT_EQ(after.end_type, before.end_type);
    EXPECT_EQ(after.connections.size(), before.connections.size());
    EXPECT_EQ(FormatSsd(*reread.document, "/esmini", "esmini.ssd"), written);
}

TEST(SsdWriterTest, RejectsControlCharacters) {
    SsdDocument document;
    document.name = std::string("bell\a");
    try {
        FormatSsd(document, "/x", "test.ssd");
        FAIL() << "No exception";
    } catch (const cosim::ConfigurationError& error) {
        EXPECT_THAT(error.Report().message, HasSubstr("control character"));
        EXPECT_EQ(error.Report().source, "test.ssd");
        EXPECT_FALSE(error.Report().hint.empty());
    }
}

TEST_F(SsdWriterFileTest, ReplacesAnExistingFile) {
    const std::filesystem::path file = directory_ / "system.ssd";
    SsdDocument document;
    document.name = "first";
    WriteSsdDocument(document, file);
    document.name = "second";
    WriteSsdDocument(document, file);
    EXPECT_THAT(test::ReadText(file), HasSubstr("name=\"second\""));
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory_), std::filesystem::directory_iterator()), 1);
}

TEST_F(SsdWriterFileTest, ReportsAMissingFolder) {
    try {
        WriteSsdDocument(SsdDocument {}, directory_ / "missing" / "system.ssd");
        FAIL() << "No exception";
    } catch (const cosim::ReportedError& error) {
        EXPECT_EQ(error.Report().severity, report::Severity::kError);
        EXPECT_THAT(error.Report().message, HasSubstr("cannot be written"));
        EXPECT_FALSE(error.Report().hint.empty());
    }
}

}  // namespace
}  // namespace vecosim::ssp
