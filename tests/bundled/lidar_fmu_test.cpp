// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The bundled lidar model lidar_32layer.fmu: its interface as the
// orchestration editor reads it from the real FMU, the build-tree folder of the bundled FMUs, and headless runs with
// vecosim-cli (esmini -> lidar -> trace writer, only with VECOSIM_BUILD_ESMINI):
// - without a CUDA device (CUDA_VISIBLE_DEVICES set empty), the lidar's first step fails with its own error that no
//   NVIDIA GPU was found, and the Error points to the GPU requirement; needs no GPU;
// - with a CUDA device (an NVIDIA driver with a GPU), it outputs SensorData with lidar detections; skipped elsewhere, so
//   it never fails in CI.
// The model has binaries for 64-bit Linux and Windows, so it is staged and tested there (bundled/lidar_32layer/CMakeLists.txt).

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "osi_sensordata.pb.h"
#include <gtest/gtest.h>

#include "cli/cli_process.h"
#include "cli/cli_test_support.h"
#include "cosim/system_model.h"
#include "engine/engine_test_support.h"
#include "fmi/fmu_interface.h"
#include "fmi/known_fmus.h"
#include "osi/trace_file_name.h"
#include "platform/bundled_fmus.h"
#include "report/report.h"
#include "ssp/ssd_system.h"
#include "support/nvidia_gpu.h"
#include "support/temp_directory.h"

namespace vecosim {
namespace {

const std::filesystem::path kLidarFmu = std::filesystem::u8path(VECOSIM_LIDAR_FMU);
constexpr const char* kLidarModelName = "lidar_32layer";

const fmi::OsmpPort* FindPort(const fmi::FmuInterface& fmu, const std::string& name) {
    const auto found = std::find_if(fmu.ports.begin(), fmu.ports.end(), [&name](const fmi::OsmpPort& port) { return port.name == name; });
    return found == fmu.ports.end() ? nullptr : &*found;
}

const fmi::ParameterInfo* FindParameter(const fmi::FmuInterface& fmu, const std::string& name) {
    const auto found = std::find_if(fmu.parameters.begin(), fmu.parameters.end(), [&name](const fmi::ParameterInfo& parameter) { return parameter.name == name; });
    return found == fmu.parameters.end() ? nullptr : &*found;
}

TEST(LidarFmuInterfaceTest, HasTheSensorPortsAndTheSensorViewConfigurationPorts) {
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kLidarFmu);

    EXPECT_EQ(fmu.model_name, kLidarModelName);
    EXPECT_EQ(fmu.model_identifier, kLidarModelName);
    ASSERT_TRUE(fmu.default_step_size);
    EXPECT_EQ(*fmu.default_step_size, "0.1");
    ASSERT_EQ(fmu.ports.size(), 4U);
    const std::vector<std::pair<std::string, std::pair<fmi::OsmpPortKind, std::string>>> expected {
        {"OSMPSensorViewIn", {fmi::OsmpPortKind::kInput, "SensorView"}},
        {"OSMPSensorDataOut", {fmi::OsmpPortKind::kOutput, "SensorData"}},
        // the sensor view configuration handshake.
        {"OSMPSensorViewInConfigRequest", {fmi::OsmpPortKind::kConfigRequest, "SensorViewConfiguration"}},
        {"OSMPSensorViewInConfig", {fmi::OsmpPortKind::kConfig, "SensorViewConfiguration"}},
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

TEST(LidarFmuInterfaceTest, HasTheSensorIdTheSixMountingParametersAndTheReturnMode) {
    // the mounting position is set with ordinary parameters.
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kLidarFmu);

    const std::vector<std::pair<std::string, std::string>> mounting {
        {"mounting_pos_x", "0.0"},      {"mounting_pos_y", "0.0"},        {"mounting_pos_z", "2.0"},
        {"mounting_orient_yaw", "0.0"}, {"mounting_orient_pitch", "0.0"}, {"mounting_orient_roll", "0.0"},
    };
    for (const auto& [name, start] : mounting) {
        SCOPED_TRACE(name);
        const fmi::ParameterInfo* parameter = FindParameter(fmu, name);
        ASSERT_NE(parameter, nullptr);
        EXPECT_EQ(parameter->type, fmi::VariableType::kReal);
        EXPECT_EQ(parameter->start, std::optional<std::string>(start));
    }
    const fmi::ParameterInfo* sensor_id = FindParameter(fmu, "sensor_id");
    ASSERT_NE(sensor_id, nullptr);
    EXPECT_EQ(sensor_id->type, fmi::VariableType::kInteger);
    // The returns reported per beam: 0 strongest (default), 1 last, 2 dual.
    const fmi::ParameterInfo* return_mode = FindParameter(fmu, "return_mode");
    ASSERT_NE(return_mode, nullptr);
    EXPECT_EQ(return_mode->type, fmi::VariableType::kInteger);
    EXPECT_EQ(return_mode->start, std::optional<std::string>("0"));
    EXPECT_EQ(fmu.parameters.size(), mounting.size() + 2);
    EXPECT_TRUE(std::none_of(fmu.parameters.begin(), fmu.parameters.end(), [](const fmi::ParameterInfo& parameter) { return parameter.looks_like_path; }));
    EXPECT_FALSE(fmu.instantiate_once_per_process);
}

TEST(LidarFmuInterfaceTest, ItsOsiVersionIsVecosimsAndItHasLinuxAndWindowsBinaries) {
    // the lidar uses OSI 3.8, like Vecosim, so there is no version Info.
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kLidarFmu);

    EXPECT_EQ(fmu.osi_version, "3.8.0");
    EXPECT_EQ(fmu.binary_platforms, (std::vector<std::string> {"linux64", "win64"}));
    EXPECT_TRUE(fmu.has_binary_for_platform);
    EXPECT_TRUE(std::none_of(fmu.problems.begin(), fmu.problems.end(), [](const report::Report& problem) { return problem.message.find("OSI version") != std::string::npos; }));
    for (const report::Report& problem : fmu.problems) {
        EXPECT_EQ(problem.severity, report::Severity::kInfo) << problem.message;
    }
}

TEST(LidarFmuInterfaceTest, IsAKnownBundledFmuFoundInTheBuildTree) {
    const test::TempDirectory root;

    const auto fmus = platform::FindBundledFmus(root.Path() / "bin", std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR));

    EXPECT_NE(std::find(fmus.begin(), fmus.end(), kLidarFmu), fmus.end());
    // the license is staged next to the FMU.
    EXPECT_TRUE(std::filesystem::is_regular_file(kLidarFmu.parent_path() / "lidar_32layer_LICENSE.md"));
    const fmi::FmuInterface fmu = fmi::ReadFmuInterface(kLidarFmu);
    const auto known = fmi::FindKnownBundledFmu(fmu.model_name, fmu.model_identifier);
    ASSERT_TRUE(known);
    EXPECT_EQ(known->display_name, "Lidar 32 layer");
    EXPECT_EQ(known->note, "Requires an NVIDIA GPU");
}

#ifdef VECOSIM_ESMINI_FMU

const std::filesystem::path kLidarScene = std::filesystem::u8path(VECOSIM_ESMINI_TEST_DATA_DIR) / "lidar_scene.xosc";
constexpr int kExitSuccess = 0;
constexpr int kExitFailure = 1;
/// The scenario's StopTrigger fires at 1 s; the step size is 0.1 s.
constexpr std::size_t kFramesOfOneSecond = 10;

// A node of a bundled FMU with a step size of 1/10 s.
cosim::NodeModel BundledNode(std::string name, const std::filesystem::path& fmu) {
    cosim::NodeModel node;
    node.name = std::move(name);
    node.kind = cosim::NodeKind::kFmu;
    node.source = fmu;
    node.step_size = engine::test::Step("1/10");
    return node;
}

class LidarRunTest : public ::testing::Test {
   protected:
    // Runs esmini -> lidar -> trace writer with vecosim-cli; the scenario ends after 1 s.
    int Run(const std::vector<std::string>& variables = {}) {
        cosim::NodeModel scenario = BundledNode("esmini", std::filesystem::u8path(VECOSIM_ESMINI_FMU));
        scenario.parameters.push_back(cosim::ParameterValue {"xosc_path", kLidarScene.u8string(), true});
        cosim::NodeModel lidar = BundledNode("lidar", kLidarFmu);
        const cosim::SystemModel system = engine::test::System(
            {std::move(scenario), std::move(lidar), engine::test::TraceWriterNode("writer", Output())},
            {engine::test::Connect("esmini", "OSMPSensorViewOut", "lidar", "OSMPSensorViewIn"), engine::test::Record("lidar", "OSMPSensorDataOut", "writer")}, "5");
        const std::filesystem::path ssd = temp_.Path() / "system" / "system.ssd";
        std::filesystem::create_directories(ssd.parent_path());
        ssp::WriteSsd(system, ssd);
        cli::test::CliProcess process({"run", ssd.u8string(), "--log-file", (temp_.Path() / "run.log").u8string()}, temp_.Path() / "process", variables);
        const int exit_code = process.Wait();
        out_ = process.Out();
        err_ = process.Err();
        return exit_code;
    }

    [[nodiscard]] std::filesystem::path Output() const { return temp_.Path() / "output"; }

    test::TempDirectory temp_;
    std::string out_;
    std::string err_;
};

TEST_F(LidarRunTest, AFailedStepWithoutGpuPointsToTheGpuRequirement) {
    // Without a CUDA device, the lidar's GPU check names the cause and its first step returns fmi2Error. Which cause
    // depends on the machine: on one with an NVIDIA driver, the hidden GPU; on one without (such as the CI runners),
    // the missing driver; with an old driver, the driver's age.
    ASSERT_EQ(Run({test::NoGpuVariable()}), kExitFailure) << out_ << err_;

    EXPECT_TRUE(cli::test::Contains(err_, "No CUDA capable NVIDIA GPU found") || cli::test::Contains(err_, "No NVIDIA driver found") ||
                cli::test::Contains(err_, "The NVIDIA driver is too old"))
        << err_;
    EXPECT_TRUE(cli::test::Contains(err_, "[Error] lidar: fmi2DoStep at t = 0 s returned fmi2Error.")) << err_;
    EXPECT_TRUE(cli::test::Contains(err_, "Hint: The bundled lidar model needs an NVIDIA RTX GPU with a current NVIDIA driver (see the documentation).")) << err_;
}

TEST_F(LidarRunTest, OutputsSensorDataWithLidarDetectionsOnAnNvidiaGpu) {
    // runs only where the NVIDIA driver sees a GPU; never in CI.
    if (!test::HasNvidiaGpu()) {
        GTEST_SKIP() << "No NVIDIA GPU: the lidar model needs one.";
    }

    ASSERT_EQ(Run(test::GpuRunVariables(VECOSIM_LIDAR_LSAN_SUPPRESSIONS)), kExitSuccess) << out_ << err_;

    const auto traces = cli::test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorData);
    const auto frames = engine::test::ReadRawFrames(traces.front());
    ASSERT_EQ(frames.size(), kFramesOfOneSecond);
    int detections = 0;
    for (const std::string& frame : frames) {
        osi3::SensorData sensor_data;
        ASSERT_TRUE(sensor_data.ParseFromString(frame));
        for (const auto& lidar : sensor_data.feature_data().lidar_sensor()) {
            detections += lidar.detection_size();
        }
    }
    RecordProperty("detections", detections);
    EXPECT_GT(detections, 0) << "the lidar sees the truck and the environment";
}

#endif

}  // namespace
}  // namespace vecosim
