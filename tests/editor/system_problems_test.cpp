// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_problems.h"

#include <gtest/gtest.h>

#include "editor/editor_test_support.h"

namespace vecosim::editor {
namespace {

using report::Severity;

// The lidar's interface: its ports, and the given problems.
InterfaceResult WithProblems(std::vector<report::Report> problems) {
    auto fmu_interface = std::make_shared<fmi::FmuInterface>();
    fmu_interface->ports = {test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView"), test::Port("OSMPSensorDataOut", fmi::OsmpPortKind::kOutput, "SensorData")};
    fmu_interface->problems = std::move(problems);
    return InterfaceResult {fmu_interface, std::nullopt};
}

ssp::SsdDocument TwoLidarsOfOneFile() {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components.push_back(test::FmuComponent("lidar2", "/fmus/lidar.fmu", {test::In("OSMPSensorViewIn"), test::Out("OSMPSensorDataOut")}));
    document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "lidar2", "OSMPSensorViewIn"));
    return document;
}

TEST(SystemProblemsTest, AValidSystemWithoutInterfacesHasNoProblems) {
    const auto problems = CollectProblems(test::EsminiLidarView(), {}, "system.ssd");

    EXPECT_TRUE(problems.empty());
    EXPECT_EQ(SummaryText(CountProblems(problems)), "no problems");
}

TEST(SystemProblemsTest, DocumentProblemsKeepTheirSubjects) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[1].step_size = "-1";
    document.connections.emplace_back(test::Link("esmini", "OSMPSensorViewOut", "lidar", "OSMPSensorViewIn"));  // fan-in

    const auto problems = CollectProblems(document, {}, "system.ssd");

    ASSERT_FALSE(problems.empty());
    EXPECT_FALSE(ProblemsOfComponent(problems, "lidar").empty());
    EXPECT_FALSE(ProblemsOfConnection(problems, 3).empty());
    EXPECT_TRUE(ProblemsOfComponent(problems, "esmini").empty());
    EXPECT_EQ(WorstSeverity(ProblemsOfComponent(problems, "lidar")), std::optional<Severity>(Severity::kError));
    EXPECT_EQ(problems.front().report.source, "system.ssd");
}

TEST(SystemProblemsTest, ProblemsOfAnFmuFileAreListedOnceForAllItsComponents) {
    // two components of the same FMU show the file's Warning, which is counted once.
    const InterfaceResults results {
        {"/fmus/lidar.fmu", WithProblems({{Severity::kWarning, "/fmus/lidar.fmu", "The OSI version is old.", "Update the FMU."}})},
        {"/fmus/esmini.fmu", InterfaceResult {nullptr, report::Report {Severity::kError, "/fmus/esmini.fmu", "The FMU file is not found.", "Locate the FMU."}}},
    };

    const auto problems = CollectProblems(TwoLidarsOfOneFile(), results, "system.ssd");

    ASSERT_EQ(problems.size(), 2U);
    EXPECT_EQ(problems[0].report.message, "The FMU file is not found.");
    EXPECT_EQ(problems[0].components, std::vector<std::string>({"esmini"}));
    EXPECT_EQ(problems[1].components, std::vector<std::string>({"lidar", "lidar2"}));
    EXPECT_EQ(ProblemsOfComponent(problems, "lidar2").size(), 1U);
    EXPECT_EQ(SummaryText(CountProblems(problems)), "1 error, 1 warning");
    EXPECT_EQ(WorstSeverity(ProblemsOfComponent(problems, "esmini")), std::optional<Severity>(Severity::kError));
    EXPECT_TRUE(ProblemsOfComponent(problems, "view").empty());
}

TEST(SystemProblemsTest, SummaryAndText) {
    EXPECT_EQ(SummaryText(ProblemCounts {2, 1, 0}), "2 errors, 1 warning");
    EXPECT_EQ(SummaryText(ProblemCounts {0, 3, 1}), "0 errors, 3 warnings, 1 info");
    EXPECT_FALSE(WorstSeverity({}).has_value());

    std::vector<SystemProblem> problems(2);
    problems[0].report = {Severity::kWarning, "a", "First.", "Fix it."};
    problems[1].report = {Severity::kInfo, "b", "Second.", ""};
    EXPECT_EQ(ProblemsText(problems), "Warning: First. Fix it.\nInfo: Second.");
    EXPECT_EQ(WorstSeverity(problems), std::optional<Severity>(Severity::kWarning));
    EXPECT_EQ(ProblemsText({}), "");
}

}  // namespace
}  // namespace vecosim::editor
