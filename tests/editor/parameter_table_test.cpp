// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/parameter_table.h"

#include <algorithm>
#include <filesystem>

#include <gtest/gtest.h>

#include "editor/built_in_interfaces.h"
#include "editor/editor_test_support.h"
#include "editor/property_values.h"
#include "editor/system_edits.h"

namespace vecosim::editor {
namespace {

fmi::ParameterInfo Parameter(std::string name, const fmi::VariableType type, std::optional<std::string> start, std::string description = {}, const bool looks_like_path = false) {
    fmi::ParameterInfo parameter;
    parameter.name = std::move(name);
    parameter.type = type;
    parameter.start = std::move(start);
    parameter.description = std::move(description);
    parameter.looks_like_path = looks_like_path;
    return parameter;
}

ssp::SsdParameter Value(std::string name, const ssp::ParameterType type, std::string value, const bool is_path = false) {
    return ssp::SsdParameter {std::move(name), type, std::move(value), is_path};
}

ssp::SsdComponent Lidar() {
    ssp::SsdComponent component = test::FmuComponent("lidar", "/fmus/lidar.fmu", {});
    component.parameters = {Value("mounting_pos_x", ssp::ParameterType::kReal, "1.2"), Value("removed", ssp::ParameterType::kInteger, "3"),
                            Value("config_file", ssp::ParameterType::kString, "/data/lidar.json", true)};
    return component;
}

std::shared_ptr<const fmi::FmuInterface> LidarInterface() {
    return test::Interface({}, {Parameter("mounting_pos_x", fmi::VariableType::kReal, "0.0", "Mounting position x in m"),
                                Parameter("return_mode", fmi::VariableType::kEnumeration, "1"), Parameter("config_file", fmi::VariableType::kString, "lidar.json", "", true),
                                Parameter("label", fmi::VariableType::kString, std::nullopt), Parameter("trace_folder", fmi::VariableType::kString, "", "", true)});
}

TEST(ParameterTableTest, FmuParametersComeFirstWithDefaultsAndSetValues) {
    const auto rows = ParameterRows(Lidar(), LidarInterface().get());

    ASSERT_EQ(rows.size(), 6U);
    EXPECT_EQ(rows[0].name, "mounting_pos_x");
    EXPECT_EQ(rows[0].type, "Real");
    EXPECT_EQ(rows[0].value, "1.2");
    EXPECT_EQ(rows[0].default_value, std::optional<std::string>("0.0"));
    EXPECT_TRUE(rows[0].modified);
    EXPECT_FALSE(rows[0].unknown_to_fmu);
    EXPECT_EQ(rows[0].description, "Mounting position x in m");

    EXPECT_EQ(rows[1].name, "return_mode");
    EXPECT_EQ(rows[1].type, "Enumeration");
    EXPECT_EQ(rows[1].value, "1");
    EXPECT_FALSE(rows[1].modified);

    EXPECT_EQ(rows[2].name, "config_file");
    EXPECT_EQ(rows[2].value, "/data/lidar.json");
    EXPECT_TRUE(rows[2].is_path);

    EXPECT_EQ(rows[3].name, "label");
    EXPECT_EQ(rows[3].value, "");
    EXPECT_FALSE(rows[3].default_value.has_value());

    // Not set: the FMU's path guess applies.
    EXPECT_EQ(rows[4].name, "trace_folder");
    EXPECT_TRUE(rows[4].is_path);
    EXPECT_FALSE(rows[4].modified);
}

TEST(ParameterTableTest, ValuesTheFmuDoesNotKnowComeLast) {
    const auto rows = ParameterRows(Lidar(), LidarInterface().get());

    ASSERT_EQ(rows.size(), 6U);
    EXPECT_EQ(rows[5].name, "removed");
    EXPECT_EQ(rows[5].type, "Integer");
    EXPECT_EQ(rows[5].value, "3");
    EXPECT_TRUE(rows[5].modified);
    EXPECT_TRUE(rows[5].unknown_to_fmu);
    EXPECT_FALSE(rows[5].default_value.has_value());
}

TEST(ParameterTableTest, WithoutInterfaceOnlyTheSsdValuesAreListed) {
    const auto rows = ParameterRows(Lidar(), nullptr);

    ASSERT_EQ(rows.size(), 3U);
    EXPECT_EQ(rows[0].name, "mounting_pos_x");
    EXPECT_TRUE(rows[0].modified);
    EXPECT_FALSE(rows[0].unknown_to_fmu);
    EXPECT_EQ(rows[2].name, "config_file");
    EXPECT_TRUE(rows[2].is_path);
    EXPECT_EQ(rows[2].type, "String");
}

TEST(ParameterTableTest, TheTraceWriterShowsItsOutputFolder) {
    ssp::SsdComponent writer = test::BuiltIn("writer", cosim::NodeKind::kTraceWriter, {test::In("OSMPIn")});
    writer.parameters = {Value("output_folder", ssp::ParameterType::kString, "/data/output", true)};
    const fmi::FmuInterface built_in = TraceWriterInterface();

    const auto rows = ParameterRows(writer, &built_in);

    ASSERT_EQ(rows.size(), 2U);
    EXPECT_EQ(rows[0].value, "/data/output");
    EXPECT_TRUE(rows[0].is_path);
    EXPECT_TRUE(rows[0].modified);
    EXPECT_EQ(rows[1].name, "format");
    EXPECT_FALSE(rows[1].modified);
}

TEST(ParameterTableTest, AGuessedPathIsAPathAlsoWhenTheFileDoesNotMarkIt) {
    // there is no switch; an SSD value without vc:Path of a parameter the FMU suggests as path is a path.
    ssp::SsdComponent lidar = Lidar();
    lidar.parameters.back().is_path = false;

    const auto rows = ParameterRows(lidar, LidarInterface().get());

    EXPECT_EQ(rows[2].name, "config_file");
    EXPECT_TRUE(rows[2].modified);
    EXPECT_TRUE(rows[2].is_path);
    // A String the FMU does not suggest as path stays text.
    EXPECT_FALSE(rows[3].is_path);
}

TEST(ParameterTableTest, SettingAGuessedPathMarksItInTheSystem) {
    // Setting a value of a guessed path marks it with vc:Path without user action.
    ssp::SsdDocument document;
    document.name = "system";
    ssp::SsdComponent lidar = Lidar();
    lidar.parameters.pop_back();  // config_file not set yet: the FMU's default applies
    document.components.push_back(lidar);
    const auto rows = ParameterRows(document.components[0], LidarInterface().get());
    ASSERT_EQ(rows[2].name, "config_file");
    ASSERT_TRUE(rows[2].is_path);
    ASSERT_FALSE(rows[2].modified);
    const std::filesystem::path base = std::filesystem::temp_directory_path() / "system";

    const ParameterCommit commit = CommitParameterText(rows[2], "scans/lidar.json", base);
    ASSERT_EQ(commit.action, CommitAction::kSet);
    EXPECT_TRUE(commit.is_path);
    const ssp::SsdDocument edited = SetPathParameter(SetParameter(document, "lidar", "config_file", commit.type, commit.value), "lidar", "config_file", commit.is_path);

    const auto& parameters = edited.components[0].parameters;
    const auto set = std::find_if(parameters.begin(), parameters.end(), [](const ssp::SsdParameter& parameter) { return parameter.name == "config_file"; });
    ASSERT_NE(set, parameters.end());
    EXPECT_TRUE(set->is_path);
    EXPECT_EQ(set->value, (base / "scans" / "lidar.json").lexically_normal().generic_u8string());
}

TEST(ParameterTableTest, TypeNames) {
    EXPECT_EQ(TypeName(fmi::VariableType::kBoolean), "Boolean");
    EXPECT_EQ(TypeName(fmi::VariableType::kInteger), "Integer");
    EXPECT_EQ(TypeName(fmi::VariableType::kString), "String");
    EXPECT_EQ(TypeName(ssp::ParameterType::kBoolean), "Boolean");
    EXPECT_EQ(TypeName(ssp::ParameterType::kReal), "Real");
}

}  // namespace
}  // namespace vecosim::editor
