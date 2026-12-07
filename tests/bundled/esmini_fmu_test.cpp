// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The bundled esmini FMU built from source: its interface as the orchestration
// editor reads it, the build-tree folder of the bundled FMUs, and headless runs with the vecosim-cli executable:
// esmini -> trace writer, and esmini -> OSMPDummySensor (two copies of protobuf in one engine process).
// esmini's wrapper (since esmini PR #861) sends esmini's messages through the FMI logger: no
// log.txt, no esmini lines on stdout, warnings and errors as reports of the node, infos only with --verbose; the
// warnings about esmini's build configuration (no PROJ, no 3D models) as Infos (known_fmus).
//
// The runs use a temporary working folder, where esmini would write its log.txt.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "cli/cli_process.h"
#include "cli/cli_test_support.h"
#include "cosim/system_model.h"
#include "engine/engine_test_support.h"
#include "fmi/fmu_archive.h"
#include "fmi/fmu_interface.h"
#include "fmi/model_description.h"
#include "osi/trace_file_name.h"
#include "platform/bundled_fmus.h"
#include "ssp/ssd_system.h"
#include "support/temp_directory.h"

namespace vecosim {
namespace {

const std::filesystem::path kEsminiFmu = std::filesystem::u8path(VECOSIM_ESMINI_FMU);
const std::filesystem::path kStopAfterOneSecond = std::filesystem::u8path(VECOSIM_ESMINI_TEST_DATA_DIR) / "stop_after_1s.xosc";
/// stop_after_1s.xosc with an event of the deprecated priority "overwrite": esmini warns while reading it.
const std::filesystem::path kDeprecatedPriority = std::filesystem::u8path(VECOSIM_ESMINI_TEST_DATA_DIR) / "deprecated_priority.xosc";
constexpr int kExitSuccess = 0;
constexpr int kExitFailure = 1;
constexpr int kExitConfigurationError = 2;
/// The name of the esmini node in the runs with messages; differs from the log category "esmini".
constexpr const char* kScenarioNode = "scenario";
/// The scenario's StopTrigger fires at 1 s; esmini's default step size is 0.1 s.
constexpr std::size_t kFramesOfOneSecond = 10;

const fmi::OsmpPort* FindPort(const fmi::FmuInterface& fmu, const std::string& name) {
    const auto found = std::find_if(fmu.ports.begin(), fmu.ports.end(), [&name](const fmi::OsmpPort& port) { return port.name == name; });
    return found == fmu.ports.end() ? nullptr : &*found;
}

const fmi::ParameterInfo* FindParameter(const fmi::FmuInterface& fmu, const std::string& name) {
    const auto found = std::find_if(fmu.parameters.begin(), fmu.parameters.end(), [&name](const fmi::ParameterInfo& parameter) { return parameter.name == name; });
    return found == fmu.parameters.end() ? nullptr : &*found;
}

// Sets the current folder of the test process for the lifetime of the object; the vecosim-cli process started meanwhile
// inherits it. The current folder is global state: the tests of this file run one after the other in one thread (CTest
// starts each test as a process of its own).
class ScopedCurrentPath {
   public:
    explicit ScopedCurrentPath(const std::filesystem::path& folder) : previous_(std::filesystem::current_path()) {
        std::filesystem::create_directories(folder);
        std::filesystem::current_path(folder);
    }

    ~ScopedCurrentPath() {
        std::error_code error;
        std::filesystem::current_path(previous_, error);
    }

    ScopedCurrentPath(const ScopedCurrentPath&) = delete;
    ScopedCurrentPath& operator=(const ScopedCurrentPath&) = delete;
    ScopedCurrentPath(ScopedCurrentPath&&) = delete;
    ScopedCurrentPath& operator=(ScopedCurrentPath&&) = delete;

   private:
    std::filesystem::path previous_;
};

TEST(EsminiFmuInterfaceTest, HasTheFourOsmpPortsWithCorrectedMessageTypes) {
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kEsminiFmu);

    EXPECT_EQ(fmu.model_identifier, "esmini");
    EXPECT_EQ(fmu.osi_version, "3.8.0");
    ASSERT_EQ(fmu.ports.size(), 4U);
    const std::vector<std::pair<std::string, std::pair<fmi::OsmpPortKind, std::string>>> expected {
        {"OSMPSensorViewOut", {fmi::OsmpPortKind::kOutput, "SensorView"}},
        {"OSMPTrafficCommandOut", {fmi::OsmpPortKind::kOutput, "TrafficCommand"}},
        {"OSMPTrafficUpdateIn", {fmi::OsmpPortKind::kInput, "TrafficUpdate"}},
        {"OSMPTrafficCommandUpdateIn", {fmi::OsmpPortKind::kInput, "TrafficCommandUpdate"}},
    };
    for (const auto& [name, kind_and_type] : expected) {
        SCOPED_TRACE(name);
        const fmi::OsmpPort* port = FindPort(fmu, name);
        ASSERT_NE(port, nullptr);
        EXPECT_EQ(port->kind, kind_and_type.first);
        EXPECT_EQ(port->message_type, kind_and_type.second);
        EXPECT_EQ(port->osi_version, "3.8.0");
    }
}

TEST(EsminiFmuInterfaceTest, HasItsParametersStepSizeAndABinaryWithoutProblems) {
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kEsminiFmu);

    ASSERT_TRUE(fmu.default_step_size);
    EXPECT_EQ(*fmu.default_step_size, "0.10");
    const fmi::ParameterInfo* xosc_path = FindParameter(fmu, "xosc_path");
    ASSERT_NE(xosc_path, nullptr);
    EXPECT_EQ(xosc_path->type, fmi::VariableType::kString);
    EXPECT_TRUE(xosc_path->looks_like_path);
    const fmi::ParameterInfo* esmini_args = FindParameter(fmu, "esmini_args");
    ASSERT_NE(esmini_args, nullptr);
    EXPECT_EQ(esmini_args->type, fmi::VariableType::kString);
    const fmi::ParameterInfo* use_viewer = FindParameter(fmu, "use_viewer");
    ASSERT_NE(use_viewer, nullptr);
    EXPECT_EQ(use_viewer->type, fmi::VariableType::kBoolean);
    EXPECT_EQ(use_viewer->start, std::optional<std::string>("false"));
    EXPECT_EQ(fmu.parameters.size(), 3U);
    EXPECT_FALSE(fmu.instantiate_once_per_process);
    EXPECT_TRUE(fmu.has_binary_for_platform);
#ifdef _WIN32
    EXPECT_EQ(fmu.binary_platforms, std::vector<std::string> {"win64"});
#else
    EXPECT_EQ(fmu.binary_platforms, std::vector<std::string> {"linux64"});
#endif
    for (const report::Report& problem : fmu.problems) {
        ADD_FAILURE() << problem.message;
    }
}

TEST(EsminiFmuInterfaceTest, HasTheLogCategoryOfEsminisMessagesAndNoSourceFiles) {
    const test::TempDirectory folder;
    const fmi::FmuArchive archive = fmi::FmuArchive::Extract(kEsminiFmu, folder.Path() / "esmini");
    const fmi::ModelDescription description = fmi::ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());

    EXPECT_TRUE(std::any_of(description.log_categories.begin(), description.log_categories.end(), [](const fmi::LogCategory& category) { return category.name == "esmini"; }));
    // The FMU ships no sources/ folder.
    EXPECT_FALSE(std::filesystem::exists(folder.Path() / "esmini" / "sources"));
    std::ifstream file(archive.ModelDescriptionPath());
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text.find("SourceFiles"), std::string::npos);
}

TEST(EsminiFmuInterfaceTest, IsFoundAsABundledFmuOfTheBuildTree) {
    const test::TempDirectory root;

    const auto fmus = platform::FindBundledFmus(root.Path() / "bin", std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR));

    EXPECT_NE(std::find(fmus.begin(), fmus.end(), kEsminiFmu), fmus.end());
}

class EsminiRunTest : public ::testing::Test {
   protected:
    // Runs vecosim-cli in the working folder <temp>/work.
    int Run(const std::filesystem::path& ssd, const std::vector<std::string>& options = {}) {
        const ScopedCurrentPath working_folder(WorkingFolder());
        std::vector<std::string> arguments {"run", ssd.u8string(), "--log-file", (temp_.Path() / "run.log").u8string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        cli::test::CliProcess process(arguments, temp_.Path() / "process");
        const int exit_code = process.Wait();
        out_ = process.Out();
        err_ = process.Err();
        return exit_code;
    }

    // An esmini node playing a scenario, with a step size of 1/10 s.
    static cosim::NodeModel EsminiNode(const std::string& name = "esmini", const std::filesystem::path& scenario = kStopAfterOneSecond) {
        cosim::NodeModel node;
        node.name = name;
        node.kind = cosim::NodeKind::kFmu;
        node.source = kEsminiFmu;
        node.step_size = engine::test::Step("1/10");
        if (!scenario.empty()) {
            node.parameters.push_back(cosim::ParameterValue {"xosc_path", scenario.u8string(), true});
        }
        return node;
    }

    // Writes a system with only an esmini node named kScenarioNode, its inputs unconnected.
    [[nodiscard]] std::filesystem::path WriteScenarioSystem(cosim::NodeModel node) const { return WriteSystem({std::move(node)}, {}); }

    // Writes the system; it would run for 5 s, but ends with the first finished component.
    [[nodiscard]] std::filesystem::path WriteSystem(std::vector<cosim::NodeModel> nodes, std::vector<cosim::ModelConnection> connections) const {
        const cosim::SystemModel system = engine::test::System(std::move(nodes), std::move(connections), "5");
        std::filesystem::create_directories(Folder());
        const std::filesystem::path ssd = Folder() / "system.ssd";
        ssp::WriteSsd(system, ssd);
        return ssd;
    }

    [[nodiscard]] std::filesystem::path Folder() const { return temp_.Path() / "system"; }

    [[nodiscard]] std::filesystem::path WorkingFolder() const { return temp_.Path() / "work"; }

    // Whether any file named log.txt was written below the temporary folder (the working folder, the system's folder,
    // the run log's folder).
    [[nodiscard]] bool AnyLogTxt() const {
        const std::filesystem::recursive_directory_iterator entries(temp_.Path());
        return std::any_of(begin(entries), end(entries), [](const std::filesystem::directory_entry& entry) { return entry.path().filename() == "log.txt"; });
    }

    [[nodiscard]] std::filesystem::path Output() const { return Folder() / "output"; }

    test::TempDirectory temp_;
    std::string out_;
    std::string err_;
};

TEST_F(EsminiRunTest, RecordsOneSecondOfSensorViewsAndFinishesWithTheScenario) {
    const auto ssd = WriteSystem({EsminiNode(), engine::test::TraceWriterNode("writer", Output())}, {engine::test::Record("esmini", "OSMPSensorViewOut", "writer")});

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    // esmini reports the end of its scenario, and the run ends with it instead of at 5 s.
    EXPECT_TRUE(cli::test::Contains(out_, "esmini has finished at t = 1 s.")) << out_;
    const auto traces = cli::test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorView);
    EXPECT_EQ(cli::test::FramesInName(traces.front()), std::optional<std::size_t>(kFramesOfOneSecond));
    const auto frames = engine::test::ReadRawFrames(traces.front());
    ASSERT_EQ(frames.size(), kFramesOfOneSecond);
    double previous_time = -1.0;
    for (const std::string& frame : frames) {
        osi3::SensorView sensor_view;
        ASSERT_TRUE(sensor_view.ParseFromString(frame));
        const double time = static_cast<double>(sensor_view.timestamp().seconds()) + static_cast<double>(sensor_view.timestamp().nanos()) * 1e-9;
        EXPECT_GT(time, previous_time);
        EXPECT_LE(time, 1.0 + 1e-9);
        previous_time = time;
        EXPECT_EQ(sensor_view.global_ground_truth().moving_object_size(), 1) << "the scenario's car";
        EXPECT_EQ(sensor_view.global_ground_truth().version().version_minor(), 8U);
    }
}

TEST_F(EsminiRunTest, FeedsTheOsmpDummySensorInOneEngineProcess) {
#ifndef VECOSIM_OSMP_DUMMY_SENSOR_FMU
    GTEST_SKIP() << "The OSMP example FMUs are not built (they need a static protobuf built with -fPIC).";
#else
    cosim::NodeModel sensor;
    sensor.name = "sensor";
    sensor.kind = cosim::NodeKind::kFmu;
    sensor.source = std::filesystem::u8path(VECOSIM_OSMP_DUMMY_SENSOR_FMU);
    sensor.step_size = engine::test::Step("1/10");
    const auto ssd =
        WriteSystem({EsminiNode(), sensor, engine::test::TraceWriterNode("writer", Output())},
                    {engine::test::Connect("esmini", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"), engine::test::Record("sensor", "OSMPSensorDataOut", "writer")});

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "esmini has finished at t = 1 s.")) << out_;
    const auto traces = cli::test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorData);
    const auto frames = engine::test::ReadRawFrames(traces.front());
    ASSERT_FALSE(frames.empty());
    EXPECT_EQ(cli::test::FramesInName(traces.front()), std::optional<std::size_t>(frames.size()));
    for (const std::string& frame : frames) {
        osi3::SensorData sensor_data;
        ASSERT_TRUE(sensor_data.ParseFromString(frame));
        ASSERT_EQ(sensor_data.sensor_view_size(), 1);
        EXPECT_EQ(sensor_data.sensor_view(0).global_ground_truth().moving_object_size(), 1) << "esmini's ground truth reached the sensor";
    }
#endif
}

TEST_F(EsminiRunTest, LeavesNoLogTxtAndPrintsNoEsminiLines) {
    const auto ssd =
        WriteSystem({EsminiNode(kScenarioNode), engine::test::TraceWriterNode("writer", Output())}, {engine::test::Record(kScenarioNode, "OSMPSensorViewOut", "writer")});

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    // esmini's log goes to the FMI logger, never to log.txt in the working folder or to stdout. Its warnings
    // are reports of the node; its infos need --verbose.
    EXPECT_FALSE(AnyLogTxt());
    EXPECT_FALSE(cli::test::Contains(out_, "esmini GIT")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[info]")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[warn]")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[esmini] Loaded ")) << out_;
    EXPECT_FALSE(cli::test::Contains(err_, "[esmini]")) << err_;
}

TEST_F(EsminiRunTest, ReportsEsminisWarningsAsWarningsOfTheNode) {
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode, kDeprecatedPriority));

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "[Warning] scenario: [esmini] Info: \"overwrite\" priority deprecated")) << out_;
    // esmini's warnings about its build configuration are Infos of the bundled esmini; the user cannot act on them.
    EXPECT_TRUE(cli::test::Contains(out_, "[Info] scenario: [esmini] CartesianToGeoPosition is unavailable because esmini was built without USE_PROJ")) << out_;
    EXPECT_TRUE(cli::test::Contains(out_, "[Info] scenario: [esmini] 3D model car_white.osgb not located")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[Warning] scenario: [esmini] CartesianToGeoPosition")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[Warning] scenario: [esmini] 3D model")) << out_;
    EXPECT_FALSE(AnyLogTxt());
}

TEST_F(EsminiRunTest, ReportsAMissingScenarioFileAsAnErrorOfTheNode) {
    const std::filesystem::path missing = temp_.Path() / "missing.xosc";
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode, missing));

    EXPECT_EQ(Run(ssd), kExitFailure) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(err_, "[Error] scenario: [esmini] Failed to initialize the scenario: " + missing.generic_u8string())) << err_;
    EXPECT_FALSE(AnyLogTxt());
}

// A scenario in a folder with characters outside ASCII, e.g. below a user name with an umlaut. esmini opens its files
// with narrow functions; on Windows they take the UTF-8 path only with the code page of vecosim-cli
// (packaging/windows/utf8.manifest).
TEST_F(EsminiRunTest, PlaysAScenarioFromAFolderWithNonAsciiCharacters) {
    const std::filesystem::path folder = temp_.Path() / std::filesystem::u8path("Prüfstand ä €");
    std::filesystem::create_directories(folder);
    std::filesystem::copy_file(kStopAfterOneSecond, folder / kStopAfterOneSecond.filename());
    std::filesystem::copy_file(kStopAfterOneSecond.parent_path() / "straight_road.xodr", folder / "straight_road.xodr");
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode, folder / kStopAfterOneSecond.filename()));

    EXPECT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "scenario has finished at t = 1 s.")) << out_ << err_;
}

TEST_F(EsminiRunTest, ShowsEsminisInfosWithVerbose) {
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode));

    ASSERT_EQ(Run(ssd, {"--verbose"}), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "[Info] scenario: [esmini] Loaded ")) << out_;
    EXPECT_FALSE(AnyLogTxt());
}

TEST_F(EsminiRunTest, WarnsThatTheViewerIsNotPartOfTheBuild) {
    cosim::NodeModel node = EsminiNode(kScenarioNode);
    node.parameters.push_back(cosim::ParameterValue {"use_viewer", true, false});
    const auto ssd = WriteScenarioSystem(std::move(node));

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "[Warning] scenario: [esmini] esmini's viewer is not part of this build")) << out_;
    EXPECT_FALSE(cli::test::Contains(err_, "[Error]")) << err_;
}

TEST_F(EsminiRunTest, RefusesASystemWithoutScenarioBeforeTheRun) {
    // Neither xosc_path nor esmini_args is set.
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode, {}));

    EXPECT_EQ(Run(ssd), kExitConfigurationError) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(err_, "[Error] scenario: esmini has no scenario")) << err_;
    EXPECT_TRUE(cli::test::Contains(err_, "Hint: Set the parameter xosc_path to an OpenSCENARIO file")) << err_;
    EXPECT_FALSE(cli::test::Contains(err_, "[esmini]")) << "refused before the FMU ran: " << err_;
}

TEST_F(EsminiRunTest, ReportsItsUnconnectedClosedLoopInputsAsInfos) {
    // The TrafficUpdate and TrafficCommandUpdate inputs are optional.
    const auto ssd = WriteScenarioSystem(EsminiNode(kScenarioNode));

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(out_, "[Info] scenario: The input OSMPTrafficUpdateIn is not connected")) << out_;
    EXPECT_TRUE(cli::test::Contains(out_, "[Info] scenario: The input OSMPTrafficCommandUpdateIn is not connected")) << out_;
    EXPECT_FALSE(cli::test::Contains(out_, "[Warning] scenario: The input")) << out_;
}

}  // namespace
}  // namespace vecosim
