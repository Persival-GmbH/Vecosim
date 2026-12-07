// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/known_fmus.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/model_description.h"
#include "report/report.h"

namespace vecosim::fmi {
namespace {

// The String parameters of an FMU with their values in the run.
StringParameterValue Values(std::map<std::string, std::string, std::less<>> values) {
    return [values = std::move(values)](const std::string_view name) -> std::optional<std::string> {
        const auto found = values.find(name);
        return found == values.end() ? std::nullopt : std::optional<std::string>(found->second);
    };
}

TEST(KnownFmusTest, RecognizesEsminiByItsModelNameAndParameters) {
    EXPECT_TRUE(IsEsminiFmu("esmini", Values({{"xosc_path", ""}, {"esmini_args", ""}})));
    EXPECT_FALSE(IsEsminiFmu("esmini", Values({{"xosc_path", ""}})));
    EXPECT_FALSE(IsEsminiFmu("OSMPDummySource", Values({{"xosc_path", ""}, {"esmini_args", ""}})));
}

TEST(KnownFmusTest, EsminiWithoutScenarioIsAnErrorOnXoscPath) {
    const auto problems = CheckKnownFmuParameters("esmini", Values({{"xosc_path", ""}, {"esmini_args", ""}}));

    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].severity, report::Severity::kError);
    EXPECT_EQ(problems[0].parameter, "xosc_path");
    EXPECT_EQ(problems[0].hint, "Set the parameter xosc_path to an OpenSCENARIO file.");
    EXPECT_FALSE(problems[0].message.empty());
}

TEST(KnownFmusTest, EsminiWithAScenarioOrArgumentsHasNoProblem) {
    EXPECT_TRUE(CheckKnownFmuParameters("esmini", Values({{"xosc_path", "/scenarios/a.xosc"}, {"esmini_args", ""}})).empty());
    EXPECT_TRUE(CheckKnownFmuParameters("esmini", Values({{"xosc_path", ""}, {"esmini_args", "--osc a.xosc"}})).empty());
}

TEST(KnownFmusTest, OtherFmusHaveNoProblems) {
    EXPECT_TRUE(CheckKnownFmuParameters("lidar", Values({{"xosc_path", ""}, {"esmini_args", ""}})).empty());
    EXPECT_TRUE(CheckKnownFmuParameters("esmini", Values({})).empty());
}

TEST(KnownFmusTest, TrafficUpdateAndTrafficCommandUpdateInputsAreOptional) {
    EXPECT_TRUE(IsOptionalInputType("TrafficUpdate"));
    EXPECT_TRUE(IsOptionalInputType("TrafficCommandUpdate"));
    EXPECT_FALSE(IsOptionalInputType("SensorView"));
    EXPECT_FALSE(IsOptionalInputType("TrafficCommand"));
    EXPECT_FALSE(IsOptionalInputType(""));
}

// A model description with the model name and String parameters.
ModelDescription Description(std::string model_name, const std::vector<std::string>& string_parameters) {
    ModelDescription description;
    description.model_name = std::move(model_name);
    std::uint32_t value_reference = 0;
    for (const std::string& name : string_parameters) {
        Variable variable;
        variable.name = name;
        variable.value_reference = value_reference++;
        variable.type = VariableType::kString;
        variable.causality = Causality::kParameter;
        description.variables.push_back(variable);
    }
    return description;
}

constexpr std::string_view kProjWarning = "CartesianToGeoPosition is unavailable because esmini was built without USE_PROJ";
constexpr std::string_view kModelWarning = "3D model car_white.osgb not located, using specified file path";

TEST(KnownFmusTest, RecognizesEsminiFromItsModelDescription) {
    EXPECT_EQ(RecognizeFmu(Description("esmini", {"xosc_path", "esmini_args"})), KnownFmu::kEsmini);
    EXPECT_EQ(RecognizeFmu(Description("esmini", {"xosc_path"})), KnownFmu::kOther);
    EXPECT_EQ(RecognizeFmu(Description("OSMPDummySource", {"xosc_path", "esmini_args"})), KnownFmu::kOther);
    ModelDescription not_strings = Description("esmini", {"xosc_path", "esmini_args"});
    not_strings.variables.back().type = VariableType::kInteger;
    EXPECT_EQ(RecognizeFmu(not_strings), KnownFmu::kOther);
}

TEST(KnownFmusTest, EsminisBuildConfigurationWarningsAreInfos) {
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, kProjWarning), report::Severity::kInfo);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, kModelWarning), report::Severity::kInfo);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, "3D model /models/truck.osgb not located, using specified file path"), report::Severity::kInfo);
}

TEST(KnownFmusTest, OtherEsminiWarningsStayWarnings) {
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, "Info: \"overwrite\" priority deprecated"), report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, "Environment 3D model road.osgb not located, using specified file path"),
              report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, "3D model car.osgb located"), report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, "CartesianToGeoPosition"), report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kWarning, ""), report::Severity::kWarning);
}

TEST(KnownFmusTest, KnownMessagesKeepTheirSeverityFromOtherFmusOrAsErrors) {
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kOther, report::Severity::kWarning, kProjWarning), report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kOther, report::Severity::kWarning, kModelWarning), report::Severity::kWarning);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kError, kProjWarning), report::Severity::kError);
    EXPECT_EQ(KnownMessageSeverity(KnownFmu::kEsmini, report::Severity::kInfo, kModelWarning), report::Severity::kInfo);
}

TEST(KnownFmusTest, RecognizesTheLidarByItsModelNameOrIdentifier) {
    EXPECT_EQ(RecognizeFmu(Description("lidar_32layer", {})), KnownFmu::kLidar32Layer);
    ModelDescription renamed = Description("Lidar", {});
    renamed.co_simulation = CoSimulation {};
    renamed.co_simulation->model_identifier = "lidar_32layer";
    EXPECT_EQ(RecognizeFmu(renamed), KnownFmu::kLidar32Layer);
    // Independent of the GUID, so newer builds are recognized as well.
    ModelDescription newer = Description("lidar_32layer", {});
    newer.guid = "{00000000-0000-0000-0000-000000000000}";
    EXPECT_EQ(RecognizeFmu(newer), KnownFmu::kLidar32Layer);
    EXPECT_EQ(RecognizeFmu(Description("lidar_64layer", {})), KnownFmu::kOther);
}

TEST(KnownFmusTest, FindsEsminiAsABundledFmu) {
    const auto esmini = FindKnownBundledFmu("esmini", "esmini");

    ASSERT_TRUE(esmini);
    EXPECT_EQ(esmini->fmu, KnownFmu::kEsmini);
    EXPECT_EQ(esmini->display_name, "esmini");
    EXPECT_FALSE(esmini->description.empty());
    EXPECT_TRUE(esmini->note.empty());
}

TEST(KnownFmusTest, FindsTheLidarAsABundledFmuThatNeedsAnNvidiaGpu) {
    const auto lidar = FindKnownBundledFmu("lidar_32layer", "lidar_32layer");

    ASSERT_TRUE(lidar);
    EXPECT_EQ(lidar->fmu, KnownFmu::kLidar32Layer);
    EXPECT_EQ(lidar->display_name, "Lidar 32 layer");
    EXPECT_FALSE(lidar->description.empty());
    EXPECT_EQ(lidar->note, "Requires an NVIDIA GPU");
    // Keyed by the model name or the model identifier.
    EXPECT_TRUE(FindKnownBundledFmu("Lidar", "lidar_32layer"));
    EXPECT_TRUE(FindKnownBundledFmu("lidar_32layer", ""));
}

TEST(KnownFmusTest, OtherFmusAreNoBundledFmus) {
    EXPECT_FALSE(FindKnownBundledFmu("OSMPDummySensor", "OSMPDummySensor"));
    EXPECT_FALSE(FindKnownBundledFmu("", ""));
    EXPECT_FALSE(FindKnownBundledFmu("Esmini", "esmini_v2"));
}

TEST(KnownFmusTest, OnlyTheLidarsStepErrorsGetTheGpuHint) {
    // The lidar's first step fails when there is no CUDA device.
    EXPECT_EQ(KnownStepErrorHint(KnownFmu::kLidar32Layer), "The bundled lidar model needs an NVIDIA RTX GPU with a current NVIDIA driver (see the documentation).");
    EXPECT_TRUE(KnownStepErrorHint(KnownFmu::kEsmini).empty());
    EXPECT_TRUE(KnownStepErrorHint(KnownFmu::kOther).empty());
}

}  // namespace
}  // namespace vecosim::fmi
