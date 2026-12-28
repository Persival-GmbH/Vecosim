// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Unit tests of the engine's nodes: the parameter check of FMU nodes and the trace writer node.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "cosim/osi_buffer.h"
#include "engine/fmu_node.h"
#include "engine/trace_writer_node.h"
#include "engine_test_support.h"
#include "fmi/model_description.h"
#include "osi/mcap_trace_reader.h"
#include "osi/trace_reader.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::engine {
namespace {

fmi::Variable MakeVariable(std::string name, const fmi::VariableType type, const fmi::Causality causality, const fmi::Variability variability = fmi::Variability::kFixed) {
    fmi::Variable variable;
    variable.name = std::move(name);
    variable.type = type;
    variable.causality = causality;
    variable.variability = variability;
    return variable;
}

fmi::ModelDescription Description() {
    fmi::ModelDescription description;
    description.variables = {MakeVariable("gain", fmi::VariableType::kReal, fmi::Causality::kParameter),
                             MakeVariable("count", fmi::VariableType::kInteger, fmi::Causality::kParameter),
                             MakeVariable("mode", fmi::VariableType::kEnumeration, fmi::Causality::kParameter),
                             MakeVariable("on", fmi::VariableType::kBoolean, fmi::Causality::kInput, fmi::Variability::kDiscrete),
                             MakeVariable("file", fmi::VariableType::kString, fmi::Causality::kParameter),
                             MakeVariable("pi", fmi::VariableType::kReal, fmi::Causality::kParameter, fmi::Variability::kConstant),
                             MakeVariable("speed", fmi::VariableType::kReal, fmi::Causality::kOutput, fmi::Variability::kContinuous)};
    return description;
}

TEST(CheckParametersTest, AcceptsValuesOfTheVariablesTypes) {
    const std::vector<cosim::ParameterValue> parameters {
        {"gain", 2.0, false}, {"count", std::int32_t {3}, false}, {"mode", std::int32_t {1}, false}, {"on", true, false}, {"file", std::string("/a/b"), true}};
    EXPECT_TRUE(CheckParameters(Description(), parameters, "node").empty());
}

TEST(CheckParametersTest, ReportsUnknownUnsettableAndMistypedValues) {
    const std::vector<cosim::ParameterValue> parameters {{"missing", 1.0, false},           {"pi", 3.0, false},    {"speed", 1.0, false},
                                                         {"gain", std::string("x"), false}, {"count", 1.0, false}, {"on", std::int32_t {1}, false}};
    const auto problems = CheckParameters(Description(), parameters, "node");
    ASSERT_EQ(problems.size(), parameters.size());
    for (const report::Report& problem : problems) {
        EXPECT_EQ(problem.severity, report::Severity::kError);
        EXPECT_EQ(problem.source, "node");
        EXPECT_FALSE(problem.hint.empty());
    }
}

TraceWriterSettings Settings(const std::filesystem::path& folder) {
    TraceWriterSettings settings;
    settings.folder = folder;
    settings.file_name = osi::TraceFileNameParts {"20261113T101500Z", osi::OsiMessageType::kSensorView, "3.8.0", "3.21.12", std::nullopt, "writer"};
    return settings;
}

cosim::OsiBufferPtr SensorViewMessage(const std::int64_t seconds) {
    osi3::SensorView view;
    view.mutable_timestamp()->set_seconds(seconds);
    const std::string bytes = view.SerializeAsString();
    return cosim::OsiBuffer::CopyOf(bytes.data(), bytes.size(), cosim::Rational(seconds));
}

TEST(TraceWriterNodeTest, IsAnEventDrivenNodeWithOneInput) {
    vecosim::test::CollectingReporter collecting;
    TraceWriterNode node("writer", Settings("unused"), collecting.reporter);

    EXPECT_EQ(node.Name(), "writer");
    ASSERT_EQ(node.Inputs().size(), 1U);
    EXPECT_EQ(node.Inputs()[0].name, "OSMPIn");
    EXPECT_EQ(node.Inputs()[0].message_type, "SensorView");
    EXPECT_TRUE(node.Outputs().empty());
    EXPECT_FALSE(node.Period());
    EXPECT_TRUE(node.FinishInitialization({}).empty());
    EXPECT_THROW(node.Step({}, cosim::Rational(0), cosim::Rational(1)), std::logic_error);
    EXPECT_TRUE(node.TracePath().empty());
    node.Shutdown();
}

TEST(TraceWriterNodeTest, WritesEveryMessageAndClosesTheTraceOnShutdown) {
    const vecosim::test::TempDirectory directory;
    vecosim::test::CollectingReporter collecting;
    TraceWriterNode node("writer", Settings(directory.Path()), collecting.reporter);

    node.Initialize(cosim::InitContext {});
    EXPECT_EQ(node.TracePath().filename(), "20261113T101500Z_sv_380_32112_incomplete_writer.osi");
    node.OnMessage(0, SensorViewMessage(1));
    node.OnMessage(0, SensorViewMessage(2));
    // Flushed after every message: readable while still open.
    EXPECT_EQ(osi::TraceReader(node.TracePath(), osi::OsiMessageType::kSensorView).FrameCount(), 2U);
    node.Shutdown();

    EXPECT_EQ(node.TracePath().filename(), "20261113T101500Z_sv_380_32112_2_writer.osi");
    EXPECT_EQ(test::FilesIn(directory.Path()).size(), 1U);
    EXPECT_EQ(collecting.sink->Count(report::Severity::kInfo), 1U);
}

TEST(TraceWriterNodeTest, WritesAMultiChannelTraceInTheMcapFormat) {
    const vecosim::test::TempDirectory directory;
    vecosim::test::CollectingReporter collecting;
    TraceWriterSettings settings = Settings(directory.Path());
    settings.file_name.format = osi::TraceFileFormat::kMcap;
    settings.topic = "source.OSMPSensorViewOut";
    TraceWriterNode node("writer", settings, collecting.reporter);

    node.Initialize(cosim::InitContext {});
    EXPECT_EQ(node.TracePath().filename(), "20261113T101500Z_sv_380_32112_incomplete_writer.mcap");
    node.OnMessage(0, SensorViewMessage(1));
    node.OnMessage(0, SensorViewMessage(2));
    // Flushed after every message: readable while still open.
    EXPECT_EQ(osi::McapTraceReader(node.TracePath(), "", {}).FrameCount(), 2U);
    node.Shutdown();

    EXPECT_EQ(node.TracePath().filename(), "20261113T101500Z_sv_380_32112_2_writer.mcap");
    osi::McapTraceReader reader(node.TracePath(), "source.OSMPSensorViewOut", {});
    EXPECT_EQ(reader.FrameCount(), 2U);
    EXPECT_EQ(reader.ReadHeader(1).timestamp, 2'000'000'000);
    EXPECT_EQ(collecting.sink->Count(report::Severity::kInfo), 1U);
}

TEST(TraceWriterNodeTest, ReportsAFileThatCannotBeCreated) {
    const vecosim::test::TempDirectory directory;
    vecosim::test::CollectingReporter collecting;
    // The output folder lies below a file, so it cannot be created.
    std::ofstream(directory.Path() / "file") << "x";
    TraceWriterNode second("writer", Settings(directory.Path() / "file" / "sub"), collecting.reporter);
    try {
        second.Initialize(cosim::InitContext {});
        FAIL() << "the folder that cannot be created is not reported";
    } catch (const cosim::RuntimeError& error) {
        EXPECT_EQ(error.Report().source, "writer");
        EXPECT_FALSE(error.Report().hint.empty());
    }
    second.Shutdown();
}

}  // namespace
}  // namespace vecosim::engine
