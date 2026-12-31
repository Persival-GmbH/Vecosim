// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_interface.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/fmu_archive.h"
#include "fmi/fmu_checks.h"
#include "fmi/load_error.h"
#include "fmi_test_support.h"
#include "support/temp_directory.h"

namespace vecosim::fmi {
namespace {

using test::CollectingReporter;
using test::MinimalModelDescription;
using test::ZipBuilder;

std::vector<std::string> Names(const std::vector<ParameterInfo>& parameters) {
    std::vector<std::string> names;
    std::transform(parameters.begin(), parameters.end(), std::back_inserter(names), [](const ParameterInfo& parameter) { return parameter.name; });
    return names;
}

std::vector<std::string> PortNames(const std::vector<OsmpPort>& ports) {
    std::vector<std::string> names;
    std::transform(ports.begin(), ports.end(), std::back_inserter(names), [](const OsmpPort& port) { return port.name; });
    return names;
}

const ParameterInfo* FindParameter(const FmuInterface& fmu_interface, const std::string& name) {
    const auto found = std::find_if(fmu_interface.parameters.begin(), fmu_interface.parameters.end(), [&name](const ParameterInfo& parameter) { return parameter.name == name; });
    return found == fmu_interface.parameters.end() ? nullptr : &*found;
}

bool HasProblem(const FmuInterface& fmu_interface, const report::Severity severity, const std::string& part) {
    return std::any_of(fmu_interface.problems.begin(), fmu_interface.problems.end(),
                       [&](const report::Report& report) { return report.severity == severity && report.message.find(part) != std::string::npos; });
}

class FmuInterfaceTest : public ::testing::Test {
   protected:
    std::filesystem::path WriteFmu(const ZipBuilder& builder, const std::string& name = "model.fmu") const {
        const std::filesystem::path path = temp_.Path() / name;
        builder.WriteTo(path);
        return path;
    }

    // Reads the interface the way the engine sees the FMU: unpack, parse, find ports, check.
    FmuInterface ReadByExtracting(const std::filesystem::path& fmu) const {
        const FmuArchive archive = FmuArchive::Extract(fmu, temp_.Path() / ("unpacked_" + fmu.stem().u8string()));
        const ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());
        CollectingReporter collecting;
        FmuInterface expected;
        expected.ports = FindOsmpPorts(description, collecting.reporter, archive.Source());
        expected.problems = collecting.sink->Reports();
        for (const report::Report& report : CheckOsmpFmu(description, expected.ports, archive.Source())) {
            expected.problems.push_back(report);
        }
        if (auto binary = CheckBinary(archive, description)) {
            expected.problems.push_back(*binary);
        }
        expected.model_name = description.model_name;
        expected.guid = description.guid;
        expected.default_step_size = description.default_experiment.step_size;
        expected.osi_version = DeclaredOsiVersion(description, expected.ports);
        expected.instantiate_once_per_process = description.co_simulation && description.co_simulation->can_be_instantiated_only_once_per_process;
        return expected;
    }

    void ExpectSameAsExtracted(const std::filesystem::path& fmu) const {
        SCOPED_TRACE(fmu.u8string());
        const FmuInterface actual = ReadFmuInterface(fmu);
        const FmuInterface expected = ReadByExtracting(fmu);
        EXPECT_EQ(actual.model_name, expected.model_name);
        EXPECT_EQ(actual.guid, expected.guid);
        EXPECT_EQ(actual.default_step_size, expected.default_step_size);
        EXPECT_EQ(actual.osi_version, expected.osi_version);
        EXPECT_EQ(actual.instantiate_once_per_process, expected.instantiate_once_per_process);
        ASSERT_EQ(actual.ports.size(), expected.ports.size());
        for (std::size_t i = 0; i < actual.ports.size(); ++i) {
            EXPECT_EQ(actual.ports[i].name, expected.ports[i].name);
            EXPECT_EQ(actual.ports[i].kind, expected.ports[i].kind);
            EXPECT_EQ(actual.ports[i].message_type, expected.ports[i].message_type);
            EXPECT_EQ(actual.ports[i].osi_version, expected.ports[i].osi_version);
            EXPECT_EQ(actual.ports[i].value_references, expected.ports[i].value_references);
        }
        ASSERT_EQ(actual.problems.size(), expected.problems.size());
        for (std::size_t i = 0; i < actual.problems.size(); ++i) {
            EXPECT_EQ(actual.problems[i].severity, expected.problems[i].severity);
            EXPECT_EQ(actual.problems[i].source, expected.problems[i].source);
            EXPECT_EQ(actual.problems[i].message, expected.problems[i].message);
            EXPECT_EQ(actual.problems[i].hint, expected.problems[i].hint);
        }
    }

    static void ExpectRejected(const std::filesystem::path& fmu, const std::string& message_part, const ExtractionLimits& limits = ExtractionLimits()) {
        try {
            ReadFmuInterface(fmu, limits);
            FAIL() << "expected a LoadError containing \"" << message_part << "\"";
        } catch (const LoadError& error) {
            EXPECT_EQ(error.Report().severity, report::Severity::kError);
            EXPECT_EQ(error.Report().source, fmu.u8string());
            EXPECT_NE(error.Report().message.find(message_part), std::string::npos) << error.Report().message;
            EXPECT_FALSE(error.Report().hint.empty());
        }
    }

    vecosim::test::TempDirectory temp_;
};

TEST_F(FmuInterfaceTest, ReadsTheTestSensor) {
    const FmuInterface sensor = ReadFmuInterface(test::TestFmu("TestSensor"));

    EXPECT_EQ(sensor.fmi_version, FmiVersion::kFmi2);
    EXPECT_EQ(sensor.model_name, "TestSensor");
    EXPECT_EQ(sensor.model_identifier, "TestSensor");
    EXPECT_EQ(sensor.description, "Vecosim test FMU");
    EXPECT_EQ(sensor.generation_tool, "Vecosim tests");
    EXPECT_EQ(sensor.guid, "{8c4e810f-3df3-4a00-8276-176fa3c9f0a1}");
    EXPECT_EQ(sensor.default_step_size, "0.1");
    EXPECT_EQ(PortNames(sensor.ports), (std::vector<std::string> {"OSMPSensorViewIn", "OSMPSensorDataOut", "OSMPSensorViewInConfigRequest", "OSMPSensorViewInConfig"}));
    EXPECT_EQ(sensor.ports[0].message_type, "SensorView");
    EXPECT_EQ(sensor.ports[1].kind, OsmpPortKind::kOutput);
    EXPECT_EQ(sensor.osi_version, "3.8.0");
    EXPECT_FALSE(sensor.instantiate_once_per_process);
    EXPECT_TRUE(sensor.has_binary_for_platform);
    EXPECT_EQ(sensor.binary_platforms, std::vector<std::string> {std::string(PlatformFolder(CurrentPlatform()))});
    EXPECT_TRUE(std::none_of(sensor.problems.begin(), sensor.problems.end(), [](const report::Report& report) { return report.severity == report::Severity::kError; }));

    // The parameters without the OSMP configuration port, which is a parameter too.
    EXPECT_EQ(Names(sensor.parameters), (std::vector<std::string> {"finish_at", "error_at", "fatal_at", "warning_at", "discard_at", "log_every_step", "terminated_status_fails",
                                                                   "check_thread", "label", "crash_at", "hang_at", "fail_initialization"}));
    const ParameterInfo* label = FindParameter(sensor, "label");
    ASSERT_NE(label, nullptr);
    EXPECT_EQ(label->type, VariableType::kString);
    EXPECT_EQ(label->variability, Variability::kFixed);
    EXPECT_EQ(label->start, "test");
    EXPECT_EQ(label->description, "Text added to the messages");
    EXPECT_FALSE(label->looks_like_path);
    EXPECT_EQ(FindParameter(sensor, "error_at")->start, "-1");
}

TEST_F(FmuInterfaceTest, ReadsTheInstantiateOnceFlag) {
    EXPECT_TRUE(ReadFmuInterface(test::TestFmu("TestSourceOncePerProcess")).instantiate_once_per_process);
    EXPECT_FALSE(ReadFmuInterface(test::TestFmu("TestSource")).instantiate_once_per_process);
}

TEST_F(FmuInterfaceTest, ReadsReferenceFmus) {
    const FmuInterface bouncing_ball = ReadFmuInterface(test::ReferenceFmu("BouncingBall"));
    EXPECT_EQ(bouncing_ball.model_name, "BouncingBall");
    EXPECT_TRUE(bouncing_ball.default_step_size.has_value());
    EXPECT_TRUE(bouncing_ball.ports.empty());
    EXPECT_TRUE(HasProblem(bouncing_ball, report::Severity::kError, "has no OSMP input or output"));
    EXPECT_NE(FindParameter(bouncing_ball, "g"), nullptr);
    EXPECT_NE(FindParameter(bouncing_ball, "e"), nullptr);
}

TEST_F(FmuInterfaceTest, GivesTheSameResultAsUnpacking) {
    for (const char* name : {"VecosimTestFmu", "VecosimTestFmuWithoutDoStep", "TestSource", "TestSourceOncePerProcess", "TestSensor", "TestTraffic", "TestLoopSource"}) {
        ExpectSameAsExtracted(test::TestFmu(name));
    }
    for (const char* name : {"BouncingBall", "Dahlquist", "Feedthrough", "Resource", "Stair", "VanDerPol"}) {
        ExpectSameAsExtracted(test::ReferenceFmu(name));
    }
#ifdef VECOSIM_OSMP_EXAMPLE_FMU_DIR
    for (const char* name : {"OSMPDummySource", "OSMPDummySensor"}) {
        ExpectSameAsExtracted(std::filesystem::path(VECOSIM_OSMP_EXAMPLE_FMU_DIR) / name / (std::string(name) + ".fmu"));
    }
#endif
}

TEST_F(FmuInterfaceTest, OnlyReportsFmi3) {
    const FmuInterface dahlquist = ReadFmuInterface(test::ReferenceFmi3Fmu("Dahlquist"));
    EXPECT_EQ(dahlquist.fmi_version, FmiVersion::kFmi3);
    EXPECT_EQ(dahlquist.model_name, "Dahlquist");
    EXPECT_FALSE(dahlquist.guid.empty());
    EXPECT_EQ(dahlquist.model_identifier, "Dahlquist");
    EXPECT_TRUE(dahlquist.ports.empty());
    ASSERT_EQ(dahlquist.problems.size(), 1U);
    EXPECT_EQ(dahlquist.problems[0].severity, report::Severity::kError);
    EXPECT_NE(dahlquist.problems[0].message.find("FMI 3.0"), std::string::npos);
}

TEST_F(FmuInterfaceTest, OnlyReportsModelExchange) {
    const std::string model_exchange = R"(<?xml version="1.0" encoding="UTF-8"?>
<fmiModelDescription fmiVersion="2.0" modelName="Plant" guid="{1}">
  <ModelExchange modelIdentifier="Plant"/>
  <ModelVariables/>
</fmiModelDescription>
)";
    const FmuInterface plant = ReadFmuInterface(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", model_exchange)));
    EXPECT_EQ(plant.model_name, "Plant");
    EXPECT_TRUE(plant.model_identifier.empty());
    EXPECT_FALSE(plant.has_binary_for_platform);
    EXPECT_TRUE(HasProblem(plant, report::Severity::kError, "does not support Co-Simulation"));
}

TEST_F(FmuInterfaceTest, ReportsAMissingBinary) {
    // A binary of the other platform only.
    const bool on_linux = CurrentPlatform() == Platform::kLinux64;
    const std::string other_platform = on_linux ? "win64" : "linux64";
    const FmuInterface minimal = ReadFmuInterface(WriteFmu(ZipBuilder()
                                                               .AddFile("modelDescription.xml", MinimalModelDescription())
                                                               .AddFile("binaries/" + other_platform + (on_linux ? "/Minimal.dll" : "/Minimal.so"), "binary")
                                                               .AddFile("binaries/darwin64/", "")
                                                               .AddFile("binaries/readme.txt", "text")));
    EXPECT_FALSE(minimal.has_binary_for_platform);
    EXPECT_EQ(minimal.binary_platforms, (std::vector<std::string> {"darwin64", other_platform}));
    EXPECT_TRUE(HasProblem(minimal, report::Severity::kError,
                           on_linux ? "has no binary for Linux 64-bit (binaries/linux64/Minimal.so)" : "has no binary for Windows 64-bit (binaries/win64/Minimal.dll)"));
}

TEST_F(FmuInterfaceTest, ReportsAnUnsafeModelIdentifier) {
    const FmuInterface unsafe = ReadFmuInterface(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription("../evil"))));
    EXPECT_FALSE(unsafe.has_binary_for_platform);
    EXPECT_TRUE(HasProblem(unsafe, report::Severity::kError, "cannot be used as a file name"));
}

TEST_F(FmuInterfaceTest, ListsParametersWithPathGuesses) {
    const std::string description = R"(<?xml version="1.0" encoding="UTF-8"?>
<fmiModelDescription fmiVersion="2.0" modelName="Scenario" guid="{2}">
  <CoSimulation modelIdentifier="Scenario"/>
  <DefaultExperiment stepSize="1/30"/>
  <ModelVariables>
    <ScalarVariable name="xosc_file" valueReference="0" causality="parameter" variability="fixed"><String start=""/></ScalarVariable>
    <ScalarVariable name="scenario" valueReference="1" causality="parameter" variability="fixed"><String start="data/highway.xosc"/></ScalarVariable>
    <ScalarVariable name="version" valueReference="2" causality="parameter" variability="tunable" description="A version"><String start="1.5"/></ScalarVariable>
    <ScalarVariable name="output_dir" valueReference="3" causality="parameter" variability="fixed"><Real start="0"/></ScalarVariable>
    <ScalarVariable name="internal" valueReference="4" causality="calculatedParameter" variability="fixed"><Real/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewOut.base.lo" valueReference="0" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewOut.base.hi" valueReference="1" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewOut.size" valueReference="2" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewInConfig.base.lo" valueReference="3" causality="parameter" variability="fixed"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewInConfig.base.hi" valueReference="4" causality="parameter" variability="fixed"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewInConfig.size" valueReference="5" causality="parameter" variability="fixed"><Integer start="0"/></ScalarVariable>
  </ModelVariables>
</fmiModelDescription>
)";
    const FmuInterface scenario = ReadFmuInterface(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", description)));
    EXPECT_EQ(scenario.default_step_size, "1/30");
    EXPECT_EQ(Names(scenario.parameters), (std::vector<std::string> {"xosc_file", "scenario", "version", "output_dir"}));
    EXPECT_TRUE(FindParameter(scenario, "xosc_file")->looks_like_path);
    EXPECT_TRUE(FindParameter(scenario, "scenario")->looks_like_path);
    EXPECT_FALSE(FindParameter(scenario, "version")->looks_like_path);
    EXPECT_EQ(FindParameter(scenario, "version")->variability, Variability::kTunable);
    EXPECT_EQ(FindParameter(scenario, "version")->description, "A version");
    // Only String parameters can be paths.
    EXPECT_FALSE(FindParameter(scenario, "output_dir")->looks_like_path);
}

TEST(LooksLikePathParameterTest, GuessesFromTheNameOrTheValue) {
    EXPECT_TRUE(LooksLikePathParameter("trace_path", ""));
    EXPECT_TRUE(LooksLikePathParameter("ConfigFile", ""));
    EXPECT_TRUE(LooksLikePathParameter("output_folder", ""));
    EXPECT_TRUE(LooksLikePathParameter("logDir", ""));
    EXPECT_TRUE(LooksLikePathParameter("working_directory", ""));
    EXPECT_TRUE(LooksLikePathParameter("xosc", ""));
    EXPECT_TRUE(LooksLikePathParameter("scenario", "highway.xosc"));
    EXPECT_TRUE(LooksLikePathParameter("scenario", "C:\\data\\x"));
    EXPECT_TRUE(LooksLikePathParameter("scenario", "/data/x"));
    EXPECT_FALSE(LooksLikePathParameter("label", "test"));
    EXPECT_FALSE(LooksLikePathParameter("version", "3.8.0"));
    EXPECT_FALSE(LooksLikePathParameter("factor", "1.5e3"));
    EXPECT_FALSE(LooksLikePathParameter("profile", "x."));
    EXPECT_FALSE(LooksLikePathParameter("sundir", ""));
    EXPECT_FALSE(LooksLikePathParameter("filename_prefix", "run"));
}

TEST_F(FmuInterfaceTest, RejectsAFileThatIsNoZip) {
    const std::filesystem::path fmu = temp_.Path() / "text.fmu";
    {
        std::ofstream file(fmu);
        file << "not a zip";
    }
    ExpectRejected(fmu, "not a valid ZIP archive");
    ExpectRejected(temp_.Path() / "missing.fmu", "cannot be opened");
}

TEST_F(FmuInterfaceTest, RejectsAnFmuWithoutModelDescription) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("binaries/linux64/Minimal.so", "binary")), "contains no modelDescription.xml");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml/", ""), "folder.fmu"), "contains no modelDescription.xml");
}

TEST_F(FmuInterfaceTest, RejectsAnInvalidModelDescription) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", "<fmiModelDescription")), "not valid XML");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", R"(<fmiModelDescription fmiVersion="1.0" modelName="x" guid="y"/>)"), "v1.fmu"), "unknown FMI version");
}

TEST_F(FmuInterfaceTest, AppliesTheLimits) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("resources/a.txt", std::string(1000, 'a')));
    ExtractionLimits model_description_limit;
    model_description_limit.max_model_description_size = 10;
    ExpectRejected(fmu, "model description is larger than the limit", model_description_limit);
    ExtractionLimits total_limit;
    total_limit.max_total_size = 500;
    ExpectRejected(fmu, "larger than the limit of 500 bytes", total_limit);
    ExtractionLimits entry_limit;
    entry_limit.max_entries = 1;
    ExpectRejected(fmu, "more than the limit of 1", entry_limit);
}

TEST_F(FmuInterfaceTest, RejectsAModelDescriptionLargerThanDeclared) {
    // A forged central directory declares fewer bytes than the entry inflates to (a ZIP bomb trick): the read stops at
    // the declared size.
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).WithDeclaredSize(16));
    ExpectRejected(fmu, "cannot be unpacked");
}

TEST_F(FmuInterfaceTest, RejectsAModelDescriptionSmallerThanDeclared) {
    const std::string text = MinimalModelDescription();
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", text).WithDeclaredSize(static_cast<std::uint32_t>(text.size() + 100)));
    ExpectRejected(fmu, "cannot be unpacked");
}

TEST_F(FmuInterfaceTest, RejectsAModelDescriptionWithAWrongChecksum) {
    std::string bytes = ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).Build();
    // The CRC-32 of the entry in the central directory (APPNOTE 4.3.12), against which the content is checked.
    constexpr std::size_t kCrcOffset = 16;
    const std::size_t central = bytes.find(std::string("PK\x01\x02", 4));
    ASSERT_NE(central, std::string::npos);
    bytes.at(central + kCrcOffset) = static_cast<char>(bytes.at(central + kCrcOffset) ^ 0x5A);
    const std::filesystem::path fmu = temp_.Path() / "crc.fmu";
    {
        std::ofstream file(fmu, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    ExpectRejected(fmu, "cannot be unpacked");
}

TEST_F(FmuInterfaceTest, AppliesTheEntryGuards) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddSymbolicLink("resources/link", "/etc/passwd")), "symbolic link");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("../outside.txt", "x"), "slip.fmu"), "outside of its folder");
}

}  // namespace
}  // namespace vecosim::fmi
