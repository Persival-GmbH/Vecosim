// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// End-to-end tests: headless runs of vecosim-cli with the bundled esmini FMU
// playing the example scenario examples/xosc/two_vehicles.xosc, compared message by message with reference traces in
// tests/data/e2e (Git LFS), and the example systems themselves:
// - esmini -> trace writer (SensorView), esmini -> Vecosim's TestSensor -> trace writer, and esmini -> OSMPDummySensor ->
//   trace writer (only where the OSMP example FMUs are built: a static protobuf built with -fPIC);
// - the example system two_vehicles, copied as Help > Open Example System does, runs headless and ends with the
//   scenario's StopTrigger;
// - the example systems validate without Errors;
// - the example system two_vehicles_with_lidar outputs lidar detections, only where an NVIDIA GPU is present.
//
// The comparison tolerates float differences (esmini's math may differ between compilers) and compares the paths of 3D
// models (model_reference), which esmini writes as absolute paths of the machine, relative to the examples folder.
// With VECOSIM_UPDATE_REFERENCE_TRACES=1 the runs write the reference traces instead (tools/update_reference_traces.sh),
// with these paths already relative, so that the references pass in any checkout.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "cli/cli_process.h"
#include "cli/cli_test_support.h"
#include "cosim/system_model.h"
#include "editor/example_copy.h"
#include "editor/system_editor.h"
#include "engine/engine_test_support.h"
#include "fmi/fmu_interface.h"
#include "osi/trace_file_name.h"
#include "osi/trace_writer.h"
#include "platform/example_systems.h"
#include "report/reporter.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_system.h"
#include "support/nvidia_gpu.h"
#include "support/temp_directory.h"

#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>
#include <google/protobuf/util/field_comparator.h>
#include <google/protobuf/util/message_differencer.h>

namespace vecosim {
namespace {

const std::filesystem::path kSourceExamples = std::filesystem::u8path(VECOSIM_SOURCE_EXAMPLE_DIR);
const std::filesystem::path kBuildExamples = std::filesystem::u8path(VECOSIM_BUILD_EXAMPLE_DIR);
const std::filesystem::path kReferences = std::filesystem::u8path(VECOSIM_E2E_REFERENCE_DIR);
const std::filesystem::path kEsminiFmu = std::filesystem::u8path(VECOSIM_ESMINI_FMU);
constexpr int kExitSuccess = 0;
/// The reference runs last 1 s with steps of 1/10 s, which keeps the reference traces small.
constexpr const char* kReferenceStep = "1/10";
constexpr const char* kReferenceEndTime = "1";
constexpr std::size_t kReferenceFrames = 10;
/// Float tolerance of the comparison.
constexpr double kFraction = 1e-9;
constexpr double kMargin = 1e-6;
/// The example's esmini runs at 1/50 s; the StopTrigger fires after about 8 s, the stopTime is 10 s.
constexpr std::size_t kExampleFramesAtStopTime = 500;

// Whether the runs write the reference traces instead of comparing with them.
bool UpdatingReferences() {
    const char* update = std::getenv("VECOSIM_UPDATE_REFERENCE_TRACES");  // NOLINT(concurrency-mt-unsafe): read before any thread starts
    return update != nullptr && std::string(update) == "1";
}

// Makes every model_reference inside the examples folder relative to it, recursively through all set fields.
void MakeModelReferencesRelative(google::protobuf::Message& message, const std::string& examples) {
    const google::protobuf::Reflection* reflection = message.GetReflection();
    std::vector<const google::protobuf::FieldDescriptor*> fields;
    reflection->ListFields(message, &fields);
    for (const google::protobuf::FieldDescriptor* field : fields) {
        if (field->cpp_type() == google::protobuf::FieldDescriptor::CPPTYPE_MESSAGE) {
            if (field->is_repeated()) {
                for (int index = 0; index < reflection->FieldSize(message, field); ++index) {
                    MakeModelReferencesRelative(*reflection->MutableRepeatedMessage(&message, field, index), examples);
                }
            } else {
                MakeModelReferencesRelative(*reflection->MutableMessage(&message, field), examples);
            }
        } else if (field->name() == "model_reference" && field->cpp_type() == google::protobuf::FieldDescriptor::CPPTYPE_STRING && !field->is_repeated()) {
            const std::optional<std::string> relative = ssp::RelativePath(ssp::NormalizePath(reflection->GetString(message, field)), examples);
            if (relative) {
                reflection->SetString(&message, field, *relative);
            }
        }
    }
}

// Writes a trace as a reference trace, with every model_reference inside the examples folder relative to it, so that
// the reference does not contain the folders of the machine it was recorded on.
template <typename Message>
void WriteReference(const std::filesystem::path& trace, const std::filesystem::path& reference, const std::string& examples) {
    std::ofstream file(reference, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(file.is_open()) << reference.u8string();
    for (const std::string& frame : engine::test::ReadRawFrames(trace)) {
        Message message;
        ASSERT_TRUE(message.ParseFromString(frame));
        MakeModelReferencesRelative(message, examples);
        const std::string bytes = message.SerializeAsString();
        const auto length = osi::EncodeTraceFrameLength(static_cast<std::uint32_t>(bytes.size()));
        file.write(length.data(), static_cast<std::streamsize>(length.size()));
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    file.close();
    ASSERT_FALSE(file.fail()) << reference.u8string();
}

// Compares a trace with its reference message by message, or writes it as the reference.
template <typename Message>
void ExpectMatchesReference(const std::filesystem::path& trace, const std::filesystem::path& reference) {
    if (UpdatingReferences()) {
        WriteReference<Message>(trace, reference, ssp::NormalizePath(kSourceExamples.generic_u8string()));
        std::cout << "Updated " << reference.u8string() << '\n';
        return;
    }
    ASSERT_TRUE(std::filesystem::is_regular_file(reference)) << "run tools/update_reference_traces.sh";
    const auto frames = engine::test::ReadRawFrames(trace);
    const auto expected_frames = engine::test::ReadRawFrames(reference);
    ASSERT_EQ(frames.size(), expected_frames.size());
    const std::string examples = ssp::NormalizePath(kSourceExamples.generic_u8string());
    google::protobuf::util::DefaultFieldComparator comparator;
    comparator.set_float_comparison(google::protobuf::util::DefaultFieldComparator::APPROXIMATE);
    comparator.SetDefaultFractionAndMargin(kFraction, kMargin);
    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
        Message actual;
        Message expected;
        ASSERT_TRUE(actual.ParseFromString(frames[frame]));
        ASSERT_TRUE(expected.ParseFromString(expected_frames[frame]));
        MakeModelReferencesRelative(actual, examples);
        MakeModelReferencesRelative(expected, examples);
        std::string differences;
        google::protobuf::util::MessageDifferencer differencer;
        differencer.set_field_comparator(&comparator);
        differencer.ReportDifferencesToString(&differences);
        EXPECT_TRUE(differencer.Compare(expected, actual)) << "frame " << frame << ": " << differences;
    }
}

// A node of the bundled esmini FMU playing the example scenario of the source tree.
cosim::NodeModel EsminiNode(const std::string& step) {
    cosim::NodeModel node;
    node.name = "esmini";
    node.kind = cosim::NodeKind::kFmu;
    node.source = kEsminiFmu;
    node.step_size = engine::test::Step(step);
    node.parameters.push_back(cosim::ParameterValue {"xosc_path", (kSourceExamples / "xosc" / "two_vehicles.xosc").u8string(), true});
    return node;
}

// The number of lidar detections in a SensorData trace.
int LidarDetections(const std::filesystem::path& trace) {
    int detections = 0;
    for (const std::string& frame : engine::test::ReadRawFrames(trace)) {
        osi3::SensorData sensor_data;
        if (!sensor_data.ParseFromString(frame)) {
            return -1;
        }
        for (const auto& lidar : sensor_data.feature_data().lidar_sensor()) {
            detections += lidar.detection_size();
        }
    }
    return detections;
}

class EndToEndTest : public ::testing::Test {
   protected:
    // Runs vecosim-cli on a system file.
    int Run(const std::filesystem::path& ssd, const std::vector<std::string>& options = {}, const std::vector<std::string>& variables = {}) {
        std::vector<std::string> arguments {"run", ssd.u8string(), "--log-file", (temp_.Path() / "run.log").u8string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        cli::test::CliProcess process(arguments, temp_.Path() / ("process" + std::to_string(runs_++)), variables);
        const int exit_code = process.Wait();
        out_ = process.Out();
        err_ = process.Err();
        return exit_code;
    }

    // Writes a reference system: esmini -> [sensor ->] trace writer, 1 s with steps of 1/10 s.
    [[nodiscard]] std::filesystem::path WriteReferenceSystem(std::optional<cosim::NodeModel> sensor) const {
        std::vector<cosim::NodeModel> nodes {EsminiNode(kReferenceStep), engine::test::TraceWriterNode("writer", Output())};
        std::vector<cosim::ModelConnection> connections;
        if (sensor) {
            connections.push_back(engine::test::Connect("esmini", "OSMPSensorViewOut", sensor->name, "OSMPSensorViewIn"));
            connections.push_back(engine::test::Record(sensor->name, "OSMPSensorDataOut", "writer"));
            nodes.push_back(std::move(*sensor));
        } else {
            connections.push_back(engine::test::Record("esmini", "OSMPSensorViewOut", "writer"));
        }
        const cosim::SystemModel system = engine::test::System(std::move(nodes), std::move(connections), kReferenceEndTime);
        const std::filesystem::path ssd = temp_.Path() / "system" / "system.ssd";
        std::filesystem::create_directories(ssd.parent_path());
        ssp::WriteSsd(system, ssd);
        return ssd;
    }

    // Runs a reference system and returns its only trace.
    std::filesystem::path RunReferenceSystem(std::optional<cosim::NodeModel> sensor, const osi::OsiMessageType type) {
        const int exit_code = Run(WriteReferenceSystem(std::move(sensor)));
        EXPECT_EQ(exit_code, kExitSuccess) << out_ << err_;
        const auto traces = cli::test::Traces(Output());
        if (traces.size() != 1U) {
            ADD_FAILURE() << "expected one trace in " << Output().u8string();
            return {};
        }
        EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), type);
        EXPECT_EQ(cli::test::FramesInName(traces.front()), std::optional<std::size_t>(kReferenceFrames));
        return traces.front();
    }

    // Copies an example system as Help > Open Example System does.
    std::filesystem::path CopyExample(const std::string& name) {
        report::Reporter reporter;
        return editor::CopyExampleSystem(kBuildExamples / "systems" / name / (name + ".ssd"), temp_.Path() / "copy" / name, reporter);
    }

    [[nodiscard]] std::filesystem::path Output() const { return temp_.Path() / "output"; }

    test::TempDirectory temp_;
    std::string out_;
    std::string err_;
    int runs_ = 0;
};

TEST_F(EndToEndTest, EsminisSensorViewMatchesItsReference) {
    const auto trace = RunReferenceSystem(std::nullopt, osi::OsiMessageType::kSensorView);
    ASSERT_FALSE(trace.empty());

    ExpectMatchesReference<osi3::SensorView>(trace, kReferences / "esmini_sensorview.osi");
    osi3::SensorView first;
    ASSERT_TRUE(first.ParseFromString(engine::test::ReadRawFrames(trace).front()));
    EXPECT_EQ(first.global_ground_truth().moving_object_size(), 2) << "the car and the truck";
}

TEST_F(EndToEndTest, TestSensorFedByEsminiMatchesItsReference) {
    const auto trace = RunReferenceSystem(engine::test::FmuNode("sensor", "TestSensor", kReferenceStep), osi::OsiMessageType::kSensorData);
    ASSERT_FALSE(trace.empty());

    ExpectMatchesReference<osi3::SensorData>(trace, kReferences / "esmini_test_sensor.osi");
}

TEST_F(EndToEndTest, OsmpDummySensorFedByEsminiMatchesItsReference) {
#ifndef VECOSIM_OSMP_DUMMY_SENSOR_FMU
    GTEST_SKIP() << "The OSMP example FMUs are not built (they need a static protobuf built with -fPIC).";
#else
    // The chain of the end-to-end test above, with two copies of protobuf in one engine process.
    cosim::NodeModel sensor;
    sensor.name = "sensor";
    sensor.kind = cosim::NodeKind::kFmu;
    sensor.source = std::filesystem::u8path(VECOSIM_OSMP_DUMMY_SENSOR_FMU);
    sensor.step_size = engine::test::Step(kReferenceStep);
    const auto trace = RunReferenceSystem(std::move(sensor), osi::OsiMessageType::kSensorData);
    ASSERT_FALSE(trace.empty());

    ExpectMatchesReference<osi3::SensorData>(trace, kReferences / "esmini_osmp_dummy_sensor.osi");
    osi3::SensorData last;
    ASSERT_TRUE(last.ParseFromString(engine::test::ReadRawFrames(trace).back()));
    EXPECT_GT(last.moving_object_size(), 0) << "the dummy sensor detects the truck";
#endif
}

TEST_F(EndToEndTest, TheTwoVehiclesExampleRunsHeadlessAndEndsWithItsStopTrigger) {
    const std::filesystem::path ssd = CopyExample("two_vehicles");

    ASSERT_EQ(Run(ssd), kExitSuccess) << out_ << err_;

    // the scenario's StopTrigger ends the run before the stopTime of 10 s; the visualizer is skipped.
    EXPECT_TRUE(cli::test::Contains(out_, "esmini: esmini has finished at t = 7.")) << out_;
    EXPECT_TRUE(cli::test::Contains(out_, "The visualizer is skipped in a headless run.")) << out_;
    const auto traces = cli::test::Traces(ssd.parent_path() / "output");
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorView);
    const auto frames = engine::test::ReadRawFrames(traces.front());
    EXPECT_EQ(cli::test::FramesInName(traces.front()), std::optional<std::size_t>(frames.size()));
    EXPECT_GT(frames.size(), kExampleFramesAtStopTime * 3 / 4);
    EXPECT_LT(frames.size(), kExampleFramesAtStopTime);
    osi3::SensorView last;
    ASSERT_TRUE(last.ParseFromString(frames.back()));
    ASSERT_EQ(last.global_ground_truth().moving_object_size(), 2);
    // The 3D models of the example are found and written with absolute paths.
    const std::string model = last.global_ground_truth().moving_object(0).model_reference();
    EXPECT_TRUE(std::filesystem::is_regular_file(std::filesystem::u8path(model))) << model;
}

TEST_F(EndToEndTest, TheExampleSystemsValidateWithoutErrors) {
    const auto examples = platform::FindExampleSystems(temp_.Path() / "bin", kBuildExamples);
    ASSERT_FALSE(examples.empty());
    for (const platform::ExampleSystem& example : examples) {
        SCOPED_TRACE(example.name);
        report::Reporter reporter;
        editor::SystemEditor system = editor::SystemEditor::Open(example.ssd, reporter);
        bool complete = true;
        for (const std::string& fmu : system.FmuFiles()) {
            if (!std::filesystem::is_regular_file(ssp::ToFilesystemPath(fmu))) {
                complete = false;  // the lidar model is staged on 64-bit Linux and Windows only, and only with Git LFS
                continue;
            }
            auto fmu_interface = std::make_shared<const fmi::FmuInterface>(fmi::ReadFmuInterface(ssp::ToFilesystemPath(fmu)));
            for (const report::Report& problem : fmu_interface->problems) {
                EXPECT_NE(problem.severity, report::Severity::kError) << problem.message;
            }
            system.SetInterface(fmu, std::move(fmu_interface));
        }
        if (!complete) {
            EXPECT_EQ(example.name, "two_vehicles_with_lidar");
            continue;
        }
        for (const ssp::ValidationIssue& issue : system.Issues()) {
            EXPECT_NE(issue.report.severity, report::Severity::kError) << issue.report.message;
        }
    }
}

TEST_F(EndToEndTest, TheLidarExampleOutputsDetectionsOnAnNvidiaGpu) {
#ifndef VECOSIM_LIDAR_LSAN_SUPPRESSIONS
    GTEST_SKIP() << "The bundled lidar model is not staged on this platform.";
#else
    if (!test::HasNvidiaGpu()) {
        GTEST_SKIP() << "No NVIDIA GPU: the lidar model needs one.";
    }
    const std::filesystem::path ssd = CopyExample("two_vehicles_with_lidar");

    ASSERT_EQ(Run(ssd, {}, test::GpuRunVariables(VECOSIM_LIDAR_LSAN_SUPPRESSIONS)), kExitSuccess) << out_ << err_;

    // esmini and the lidar both run at 1/10 s, so the StopTrigger after about 7.9 s ends the run at the step at 8 s.
    EXPECT_TRUE(cli::test::Contains(out_, "esmini: esmini has finished at t = 8 s.")) << out_;
    const auto traces = cli::test::Traces(ssd.parent_path() / "output");
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_EQ(osi::MessageTypeFromTraceFileName(traces.front()), osi::OsiMessageType::kSensorData);
    const int detections = LidarDetections(traces.front());
    RecordProperty("detections", detections);
    EXPECT_GT(detections, 0) << "the lidar sees the truck and the environment";
#endif
}

}  // namespace
}  // namespace vecosim
