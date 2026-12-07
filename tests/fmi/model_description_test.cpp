// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/model_description.h"

#include <string>

#include <gtest/gtest.h>

#include "fmi/load_error.h"
#include "fmi_test_support.h"

namespace vecosim::fmi {
namespace {

using test::ReadTestFile;
using test::TestDataDirectory;

constexpr const char* kSource = "sensor.fmu";

// Parses the XML and returns the report of the expected LoadError.
report::Report ParseError(const std::string& xml) {
    try {
        ParseModelDescription(xml, kSource);
    } catch (const LoadError& error) {
        return error.Report();
    }
    ADD_FAILURE() << "expected a LoadError";
    return {};
}

std::string WithVariables(const std::string& variables) {
    return R"(<?xml version="1.0"?><fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><CoSimulation modelIdentifier="M"/><ModelVariables>)" + variables +
           "</ModelVariables></fmiModelDescription>";
}

TEST(ModelDescriptionTest, ReadsTheModelAttributes) {
    const ModelDescription description = ReadModelDescription(TestDataDirectory() / "osmp_dummy_sensor.xml", kSource);

    EXPECT_EQ(description.fmi_version, FmiVersion::kFmi2);
    EXPECT_EQ(description.model_name, "OSMP Dummy Sensor FMU");
    EXPECT_EQ(description.guid, "{8c4e810f-3df3-4a00-8276-176fa3c9f000}");
    EXPECT_EQ(description.generation_tool, "PMSF Manual FMU Framework");
    EXPECT_EQ(description.variable_naming_convention, "structured");
    EXPECT_FALSE(description.has_model_exchange);
}

TEST(ModelDescriptionTest, ReadsTheCoSimulationCapabilities) {
    const ModelDescription description = ParseModelDescription(ReadTestFile("osmp_dummy_sensor.xml"), kSource);

    ASSERT_TRUE(description.co_simulation);
    EXPECT_EQ(description.co_simulation->model_identifier, "OSMPDummySensor");
    EXPECT_TRUE(description.co_simulation->can_handle_variable_communication_step_size);
    EXPECT_TRUE(description.co_simulation->can_not_use_memory_management_functions);
    EXPECT_FALSE(description.co_simulation->needs_execution_tool);
    EXPECT_FALSE(description.co_simulation->can_be_instantiated_only_once_per_process);
    EXPECT_FALSE(description.co_simulation->can_get_and_set_fmu_state);
}

TEST(ModelDescriptionTest, ReadsAllCapabilityFlags) {
    const ModelDescription description = ParseModelDescription(
        R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><CoSimulation modelIdentifier="M" needsExecutionTool="true"
           canInterpolateInputs="1" maxOutputDerivativeOrder="2" canRunAsynchronuously="true" canBeInstantiatedOnlyOncePerProcess="true"
           canGetAndSetFMUstate="true" canSerializeFMUstate="true" providesDirectionalDerivative="true"/><ModelExchange modelIdentifier="M"/></fmiModelDescription>)",
        kSource);

    ASSERT_TRUE(description.co_simulation);
    const CoSimulation& co_simulation = *description.co_simulation;
    EXPECT_TRUE(co_simulation.needs_execution_tool);
    EXPECT_TRUE(co_simulation.can_interpolate_inputs);
    EXPECT_EQ(co_simulation.max_output_derivative_order, 2U);
    EXPECT_TRUE(co_simulation.can_run_asynchronously);
    EXPECT_TRUE(co_simulation.can_be_instantiated_only_once_per_process);
    EXPECT_TRUE(co_simulation.can_get_and_set_fmu_state);
    EXPECT_TRUE(co_simulation.can_serialize_fmu_state);
    EXPECT_TRUE(co_simulation.provides_directional_derivative);
    EXPECT_TRUE(description.has_model_exchange);
}

TEST(ModelDescriptionTest, KeepsTheDefaultExperimentAsText) {
    const ModelDescription sensor = ParseModelDescription(ReadTestFile("osmp_dummy_sensor.xml"), kSource);
    const ModelDescription ball = ParseModelDescription(ReadTestFile("no_osmp.xml"), kSource);

    EXPECT_EQ(sensor.default_experiment.start_time, "0.0");
    EXPECT_EQ(sensor.default_experiment.step_size, "0.020");
    EXPECT_FALSE(sensor.default_experiment.stop_time);
    EXPECT_EQ(ball.default_experiment.stop_time, "3");
    EXPECT_EQ(ball.default_experiment.step_size, "0.01");
}

TEST(ModelDescriptionTest, ReadsLogCategoriesAndTheOsmpAnnotation) {
    const ModelDescription description = ParseModelDescription(ReadTestFile("osmp_dummy_sensor.xml"), kSource);

    ASSERT_EQ(description.log_categories.size(), 3U);
    EXPECT_EQ(description.log_categories.at(1).name, "OSMP");
    EXPECT_EQ(description.log_categories.at(1).description, "Enable OSMP-related logging");
    ASSERT_TRUE(description.osmp);
    EXPECT_EQ(description.osmp->version, "1.6.0");
    EXPECT_EQ(description.osmp->osi_version, "3.8.0");
}

TEST(ModelDescriptionTest, ReadsAllScalarVariables) {
    const ModelDescription description = ParseModelDescription(ReadTestFile("osmp_dummy_sensor.xml"), kSource);

    ASSERT_EQ(description.variables.size(), 15U);
    const Variable* lo = FindVariable(description, "OSMPSensorViewIn.base.lo");
    ASSERT_NE(lo, nullptr);
    EXPECT_EQ(lo->value_reference, 0U);
    EXPECT_EQ(lo->type, VariableType::kInteger);
    EXPECT_EQ(lo->causality, Causality::kInput);
    EXPECT_EQ(lo->variability, Variability::kDiscrete);
    EXPECT_EQ(lo->start, "0");
    ASSERT_TRUE(lo->osmp);
    EXPECT_EQ(lo->osmp->name, "OSMPSensorViewIn");
    EXPECT_EQ(lo->osmp->role, "base.lo");
    EXPECT_EQ(lo->osmp->mime_type, "application/x-open-simulation-interface; type=SensorView; version=3.8.0");

    const Variable* request = FindVariable(description, "OSMPSensorViewInConfigRequest.size");
    ASSERT_NE(request, nullptr);
    EXPECT_EQ(request->causality, Causality::kCalculatedParameter);
    EXPECT_EQ(request->variability, Variability::kFixed);
    EXPECT_FALSE(request->start);

    const Variable* range = FindVariable(description, "nominalrange");
    ASSERT_NE(range, nullptr);
    EXPECT_EQ(range->type, VariableType::kReal);
    EXPECT_EQ(range->causality, Causality::kParameter);
    EXPECT_EQ(range->start, "135.0");
    EXPECT_FALSE(range->osmp);

    EXPECT_EQ(FindVariable(description, "valid")->type, VariableType::kBoolean);
    EXPECT_EQ(FindVariable(description, "missing"), nullptr);
}

TEST(ModelDescriptionTest, UsesTheFmiDefaultsForCausalityAndVariability) {
    const ModelDescription description = ParseModelDescription(WithVariables(R"(<ScalarVariable name="x" valueReference="7"><String start="a"/></ScalarVariable>)"), kSource);

    ASSERT_EQ(description.variables.size(), 1U);
    EXPECT_EQ(description.variables.front().causality, Causality::kLocal);
    EXPECT_EQ(description.variables.front().variability, Variability::kContinuous);
    EXPECT_EQ(description.variables.front().type, VariableType::kString);
}

TEST(ModelDescriptionTest, AcceptsAnFmuWithoutCoSimulation) {
    const ModelDescription description =
        ParseModelDescription(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><ModelExchange modelIdentifier="M"/></fmiModelDescription>)", kSource);

    EXPECT_FALSE(description.co_simulation);
    EXPECT_TRUE(description.has_model_exchange);
}

TEST(ModelDescriptionTest, RecognizesFmi3AndRejectsIt) {
    const report::Report report = ParseError(ReadTestFile("fmi3.xml"));

    EXPECT_EQ(report.severity, report::Severity::kError);
    EXPECT_EQ(report.source, kSource);
    EXPECT_NE(report.message.find("FMI 3.0"), std::string::npos) << report.message;
    EXPECT_NE(report.message.find("not support"), std::string::npos) << report.message;
    EXPECT_NE(report.hint.find("FMI 2.0"), std::string::npos) << report.hint;
}

TEST(ModelDescriptionTest, RejectsUnknownFmiVersions) {
    const report::Report report = ParseError(R"(<fmiModelDescription fmiVersion="1.0" modelName="M" guid="{1}"/>)");

    EXPECT_NE(report.message.find("1.0"), std::string::npos);
}

TEST(ModelDescriptionTest, ReportsMalformedXmlWithTheLine) {
    const report::Report report = ParseError(ReadTestFile("malformed.xml"));

    EXPECT_EQ(report.severity, report::Severity::kError);
    EXPECT_NE(report.message.find("not valid XML"), std::string::npos) << report.message;
    EXPECT_NE(report.message.find("line 9"), std::string::npos) << report.message;
    EXPECT_FALSE(report.hint.empty());
}

TEST(ModelDescriptionTest, RejectsOtherXmlDocuments) {
    EXPECT_NE(ParseError("<SystemStructureDescription/>").message.find("fmiModelDescription"), std::string::npos);
    EXPECT_NE(ParseError("").message.find("not valid XML"), std::string::npos);
}

TEST(ModelDescriptionTest, RejectsMissingRequiredAttributes) {
    EXPECT_NE(ParseError(R"(<fmiModelDescription fmiVersion="2.0" modelName="M"/>)").message.find("guid"), std::string::npos);
    EXPECT_NE(ParseError(R"(<fmiModelDescription modelName="M" guid="{1}"/>)").message.find("fmiVersion"), std::string::npos);
    EXPECT_NE(ParseError(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><CoSimulation/></fmiModelDescription>)").message.find("modelIdentifier"),
              std::string::npos);
    EXPECT_NE(ParseError(WithVariables(R"(<ScalarVariable name="x"><Real/></ScalarVariable>)")).message.find("valueReference"), std::string::npos);
}

TEST(ModelDescriptionTest, RejectsInvalidVariables) {
    EXPECT_NE(ParseError(WithVariables(R"(<ScalarVariable name="x" valueReference="-1"><Real/></ScalarVariable>)")).message.find("unsigned"), std::string::npos);
    EXPECT_NE(ParseError(WithVariables(R"(<ScalarVariable name="x" valueReference="1" causality="sideways"><Real/></ScalarVariable>)")).message.find("causality"),
              std::string::npos);
    EXPECT_NE(ParseError(WithVariables(R"(<ScalarVariable name="x" valueReference="1" variability="sometimes"><Real/></ScalarVariable>)")).message.find("variability"),
              std::string::npos);
    EXPECT_NE(ParseError(WithVariables(R"(<ScalarVariable name="x" valueReference="1"/>)")).message.find("no type"), std::string::npos);
    EXPECT_NE(ParseError(R"(<fmiModelDescription fmiVersion="2.0" modelName="M" guid="{1}"><CoSimulation modelIdentifier="M" needsExecutionTool="maybe"/></fmiModelDescription>)")
                  .message.find("needsExecutionTool"),
              std::string::npos);
}

TEST(ModelDescriptionTest, ReportsAMissingFile) {
    try {
        ReadModelDescription(TestDataDirectory() / "missing.xml", kSource);
        FAIL() << "expected a LoadError";
    } catch (const LoadError& error) {
        EXPECT_EQ(error.Report().source, kSource);
        EXPECT_NE(error.Report().message.find("modelDescription.xml"), std::string::npos);
    }
}

}  // namespace
}  // namespace vecosim::fmi
