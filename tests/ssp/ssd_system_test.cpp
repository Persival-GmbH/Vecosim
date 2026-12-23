// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_system.h"

#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <variant>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "ssd_test_support.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"
#include "support/collecting_reporter.h"

namespace vecosim::ssp {
namespace {

using cosim::Rational;

SsdDocument AllFeatures() {
    const SsdReadResult result =
        ParseSsd(test::WithoutHeaderComments(test::ReadText(test::SsdDataDirectory() / "systems" / "all_features.ssd")), "/project/systems", "all_features.ssd");
    EXPECT_TRUE(result.document);
    return result.document.value_or(SsdDocument {});
}

TEST(SsdSystemTest, ConvertsADocumentIntoASystemModel) {
    const cosim::SystemModel model = ToSystemModel(AllFeatures(), "all_features.ssd");
    EXPECT_EQ(model.name, "all & features");
    ASSERT_EQ(model.nodes.size(), 5U);

    const cosim::NodeModel& esmini = model.nodes[0];
    EXPECT_EQ(esmini.kind, cosim::NodeKind::kFmu);
    EXPECT_EQ(esmini.source.generic_u8string(), "/project/fmus/esmini.fmu");
    EXPECT_EQ(esmini.step_size, Rational(1, 20));
    ASSERT_EQ(esmini.parameters.size(), 3U);
    EXPECT_EQ(std::get<std::string>(esmini.parameters[0].value), "/project/scenarios/cut in.xosc");
    EXPECT_TRUE(esmini.parameters[0].is_path);
    EXPECT_FALSE(esmini.parameters[1].is_path);
    EXPECT_EQ(std::get<bool>(esmini.parameters[2].value), false);
    ASSERT_TRUE(esmini.geometry);
    EXPECT_EQ(esmini.geometry->x1, -704.0);
    EXPECT_EQ(esmini.geometry->y2, 51.0);

    const cosim::NodeModel& driver = model.nodes[1];
    EXPECT_EQ(driver.step_size, Rational(1, 30));
    EXPECT_EQ(std::get<std::int32_t>(driver.parameters[0].value), -42);
    EXPECT_EQ(std::get<double>(driver.parameters[1].value), 1e-3);
    EXPECT_FALSE(driver.geometry);

    EXPECT_FALSE(model.nodes[2].step_size);
    EXPECT_EQ(model.nodes[3].kind, cosim::NodeKind::kTraceWriter);
    EXPECT_TRUE(model.nodes[3].source.empty());
    EXPECT_EQ(model.nodes[4].kind, cosim::NodeKind::kVisualizer);
    EXPECT_EQ(model.nodes[4].ground_truth_input, "OSMPIn[2]");

    ASSERT_EQ(model.connections.size(), 6U);
    EXPECT_EQ(model.connections[2].from.node, "driver");
    EXPECT_EQ(model.connections[2].to.port, "OSMPTrafficUpdateIn");
    EXPECT_EQ(model.start_time, Rational());
    EXPECT_FALSE(model.stop_time);
    EXPECT_EQ(model.end_type, cosim::EndType::kEndTime);
    EXPECT_FALSE(model.pacing);
}

TEST(SsdSystemTest, UsesDefaultsForMissingSettings) {
    SsdDocument document;
    document.experiment.stop_time = "1/3";
    document.experiment.pacing = cosim::PacingMode::kUnlimited;
    const cosim::SystemModel model = ToSystemModel(document, "x.ssd");
    EXPECT_EQ(model.start_time, Rational());
    EXPECT_EQ(model.stop_time, Rational(1, 3));
    EXPECT_EQ(model.end_type, cosim::EndType::kFirstComponent);
    EXPECT_EQ(model.pacing, cosim::PacingMode::kUnlimited);
    EXPECT_EQ(model.execution, cosim::ExecutionMode::kSequential);
}

TEST(SsdSystemTest, ConvertsTheExecutionSettingsBothWays) {
    SsdDocument document = AllFeatures();
    document.experiment.execution = cosim::ExecutionMode::kParallel;
    document.components[1].exclude_from_parallel = true;

    const cosim::SystemModel model = ToSystemModel(document, "x.ssd");
    EXPECT_EQ(model.execution, cosim::ExecutionMode::kParallel);
    EXPECT_FALSE(model.nodes[0].exclude_from_parallel);
    EXPECT_TRUE(model.nodes[1].exclude_from_parallel);

    const SsdDocument again = FromSystemModel(model);
    EXPECT_EQ(again.experiment.execution, cosim::ExecutionMode::kParallel);
    EXPECT_TRUE(again.components[1].exclude_from_parallel);
    // The default is not written.
    EXPECT_FALSE(FromSystemModel(ToSystemModel(AllFeatures(), "x.ssd")).experiment.execution);
}

TEST(SsdSystemTest, RefusesAnInvalidDocument) {
    SsdDocument document = AllFeatures();
    document.components[1].step_size = "-1";
    try {
        ToSystemModel(document, "x.ssd");
        FAIL() << "No exception";
    } catch (const cosim::ConfigurationError& error) {
        EXPECT_THAT(error.Report().message, testing::HasSubstr("\"-1\""));
        EXPECT_EQ(error.Report().source, "x.ssd");
    }
}

// The nodes of two models are the same, as far as the SSD keeps them.
void ExpectSameNodes(const cosim::SystemModel& again, const cosim::SystemModel& model) {
    ASSERT_EQ(again.nodes.size(), model.nodes.size());
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
        EXPECT_EQ(again.nodes[i].name, model.nodes[i].name);
        EXPECT_EQ(again.nodes[i].kind, model.nodes[i].kind);
        EXPECT_EQ(again.nodes[i].source, model.nodes[i].source);
        EXPECT_EQ(again.nodes[i].step_size, model.nodes[i].step_size);
        ASSERT_EQ(again.nodes[i].parameters.size(), model.nodes[i].parameters.size());
        for (std::size_t j = 0; j < model.nodes[i].parameters.size(); ++j) {
            EXPECT_EQ(again.nodes[i].parameters[j].value, model.nodes[i].parameters[j].value);
            EXPECT_EQ(again.nodes[i].parameters[j].is_path, model.nodes[i].parameters[j].is_path);
        }
        EXPECT_EQ(again.nodes[i].geometry.has_value(), model.nodes[i].geometry.has_value());
        EXPECT_EQ(again.nodes[i].ground_truth_input, model.nodes[i].ground_truth_input);
        EXPECT_EQ(again.nodes[i].exclude_from_parallel, model.nodes[i].exclude_from_parallel);
    }
}

TEST(SsdSystemTest, RoundTripsASystemModel) {
    const cosim::SystemModel model = ToSystemModel(AllFeatures(), "all_features.ssd");
    const SsdDocument document = FromSystemModel(model);
    const cosim::SystemModel again = ToSystemModel(document, "x.ssd");
    ExpectSameNodes(again, model);
    EXPECT_EQ(again.connections.size(), model.connections.size());
    EXPECT_EQ(again.end_type, model.end_type);
    // The ports come from the connections, in connection order.
    ASSERT_EQ(document.components[0].ports.size(), 2U);
    EXPECT_EQ(document.components[0].ports[0].name, "OSMPSensorViewOut");
    EXPECT_EQ(document.components[0].ports[1].direction, PortDirection::kInput);
    EXPECT_EQ(document.components[4].ports.size(), 2U);
    EXPECT_EQ(document.components[0].step_size, "1/20");
    EXPECT_EQ(document.components[0].geometry->x1, "-704");
    EXPECT_EQ(document.components[1].parameters[1].value, "0.001");
    EXPECT_EQ(document.experiment.start_time, "0");
}

TEST(SsdSystemTest, FormatsDecimals) {
    EXPECT_EQ(FormatDecimal(Rational(10)), "10");
    EXPECT_EQ(FormatDecimal(Rational(-3)), "-3");
    EXPECT_EQ(FormatDecimal(Rational(1, 4)), "0.25");
    EXPECT_EQ(FormatDecimal(Rational(1, 50)), "0.02");
    EXPECT_EQ(FormatDecimal(Rational(-7, 1000)), "-0.007");
    EXPECT_EQ(FormatDecimal(Rational(359, 10)), "35.9");
    EXPECT_EQ(FormatDecimal(Rational(1, 3)), "0.3333333333333333");
    EXPECT_EQ(FormatDecimal(Rational(1, std::int64_t {1} << 62)), FormatDouble(1.0 / 4611686018427387904.0));
    EXPECT_EQ(FormatDouble(135.0), "135");
    EXPECT_EQ(FormatDouble(0.1), "0.1");
    EXPECT_EQ(FormatDouble(-133.5), "-133.5");
}

TEST(SsdSystemTest, RefusesToWriteAModelThatCannotBeReadBack) {
    cosim::SystemModel model;
    cosim::NodeModel node;
    node.name = "a";
    node.geometry = cosim::Geometry {0.0, 0.0, std::numeric_limits<double>::infinity(), 1.0};
    model.nodes = {node, node};
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "vecosim_ssd_system_test_invalid.ssd";
    EXPECT_THROW(WriteSsd(model, file), cosim::ConfigurationError);
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_TRUE(FromSystemModel(model).components[0].source.empty());
}

TEST(SsdSystemTest, ReadsAndWritesFiles) {
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "vecosim_ssd_system_test";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "systems");
    std::filesystem::copy_file(test::SsdDataDirectory() / "dummy_sensor.ssd", directory / "systems" / "dummy_sensor.ssd");

    test::CollectingReporter collecting;
    const cosim::SystemModel model = ReadSsd(directory / "systems" / "dummy_sensor.ssd", collecting.reporter);
    EXPECT_EQ(model.nodes[0].source.lexically_normal(), std::filesystem::absolute(directory / "systems" / "fmus" / "OSMPDummySource.fmu").lexically_normal());
    EXPECT_EQ(model.stop_time, Rational(10));

    WriteSsd(model, directory / "moved.ssd");
    const std::string written = test::ReadText(directory / "moved.ssd");
    EXPECT_THAT(written, testing::HasSubstr("source=\"systems/fmus/OSMPDummySource.fmu\""));
    EXPECT_THAT(written, testing::HasSubstr("<ssv:String value=\"systems/output\"/>"));
    EXPECT_THAT(written, testing::HasSubstr("<vc:Path parameter=\"output_folder\"/>"));
    EXPECT_EQ(ReadSsd(directory / "moved.ssd", collecting.reporter).nodes.size(), 3U);
    EXPECT_EQ(collecting.sink->Reports().size(), 0U);
    std::filesystem::remove_all(directory);
}

}  // namespace
}  // namespace vecosim::ssp
