// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// OSMP tests with the example FMUs of the OSMP project: OSMPDummySource and OSMPDummySensor are loaded into
// the test process and exchange OSI messages by pointer through Vecosim's OSMP exchange.
// Each FMU and the test carry their own copy of OSI and protobuf; see tests/fmus/osmp_examples/CMakeLists.txt.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include "osi_sensorviewconfiguration.pb.h"
#include <gtest/gtest.h>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "fmi/fmu.h"
#include "fmi/fmu_archive.h"
#include "fmi/fmu_checks.h"
#include "fmi/model_description.h"
#include "fmi/osmp_configuration.h"
#include "fmi/osmp_exchange.h"
#include "fmi/osmp_ports.h"
#include "fmi_test_support.h"
#include "support/temp_directory.h"

#include <google/protobuf/util/message_differencer.h>

namespace vecosim::fmi {
namespace {

constexpr std::int64_t kStepsPerSecond = 50;  // Both examples declare a step size of 20 ms.
constexpr double kStepSize = 1.0 / static_cast<double>(kStepsPerSecond);
constexpr double kStopTime = 10.0;
constexpr std::uint64_t kHostVehicleId = 14;
constexpr int kSourceVehicles = 10;
constexpr double kNanosecondsPerSecond = 1e9;
constexpr double kTimeTolerance = 1e-6;

std::filesystem::path OsmpExampleFmu(const std::string& name) { return std::filesystem::path(VECOSIM_OSMP_EXAMPLE_FMU_DIR) / name / (name + ".fmu"); }

template <typename Stamped>
double TimestampOf(const Stamped& message) {
    return static_cast<double>(message.timestamp().seconds()) + static_cast<double>(message.timestamp().nanos()) / kNanosecondsPerSecond;
}

template <typename Message>
Message ParseAs(const cosim::OsiBufferPtr& buffer) {
    Message message;
    if (buffer == nullptr || !message.ParseFromArray(buffer->Data(), static_cast<int>(buffer->Size()))) {
        throw std::runtime_error("no valid message");
    }
    return message;
}

// Checks one step of the pair: the source stamps its sensor view with the end of the step and moves ten vehicles; the
// sensor stamps its output likewise, embeds the sensor view it received and detects vehicles ahead of the host vehicle.
void ExpectSensorDataOfSensorView(const osi3::SensorView& view, const osi3::SensorData& data, const double end_of_step) {
    SCOPED_TRACE("step ending at " + std::to_string(end_of_step));
    EXPECT_NEAR(TimestampOf(view), end_of_step, kTimeTolerance);
    ASSERT_EQ(view.global_ground_truth().moving_object_size(), kSourceVehicles);
    EXPECT_EQ(view.host_vehicle_id().value(), kHostVehicleId);
    std::set<std::uint64_t> other_vehicles;
    for (const osi3::MovingObject& object : view.global_ground_truth().moving_object()) {
        if (object.id().value() != kHostVehicleId) {
            other_vehicles.insert(object.id().value());
        }
    }

    EXPECT_NEAR(TimestampOf(data), end_of_step, kTimeTolerance);
    ASSERT_EQ(data.sensor_view_size(), 1);
    EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(data.sensor_view(0), view));
    ASSERT_GT(data.moving_object_size(), 0);
    for (const osi3::DetectedMovingObject& detected : data.moving_object()) {
        ASSERT_EQ(detected.header().ground_truth_id_size(), 1);
        EXPECT_EQ(other_vehicles.count(detected.header().ground_truth_id(0).value()), 1U);
        EXPECT_GT(detected.base().position().x(), 0.0);
    }
}

// An example FMU with its OSMP ports.
struct LoadedFmu {
    std::unique_ptr<Fmu> fmu;
    std::vector<OsmpPort> ports;

    [[nodiscard]] const OsmpPort& Port(const std::string& name) const {
        const auto found = std::find_if(ports.begin(), ports.end(), [&name](const OsmpPort& port) { return port.name == name; });
        if (found == ports.end()) {
            throw std::runtime_error("no port " + name);
        }
        return *found;
    }

    [[nodiscard]] ValueReference Reference(const std::string& name) const {
        const Variable* variable = FindVariable(fmu->Description(), name);
        if (variable == nullptr) {
            throw std::runtime_error("no variable " + name);
        }
        return variable->value_reference;
    }
};

class OsmpExamplesTest : public ::testing::Test {
   protected:
    LoadedFmu Load(const std::string& example, const std::string& instance_name) {
        FmuArchive archive = FmuArchive::Extract(OsmpExampleFmu(example), temp_.Path() / instance_name);
        ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());
        LoadedFmu loaded;
        loaded.ports = FindOsmpPorts(description, collecting_.reporter, archive.Source());
        for (const report::Report& report : CheckOsmpFmu(description, loaded.ports, archive.Source())) {
            collecting_.reporter.Submit(report);
        }
        loaded.fmu = LoadFmu(std::move(archive), std::move(description), instance_name, collecting_.reporter);
        return loaded;
    }

    // Instantiates an FMU and brings it into the initialization mode.
    static void EnterInitialization(Fmu& fmu) {
        fmu.Instantiate(false);
        fmu.SetupExperiment(0.0, kStopTime);
        fmu.EnterInitializationMode();
    }

    // Initializes the sensor with the configuration handshake; the configuration lives until the mode is left.
    void StartSensor(const LoadedFmu& sensor) {
        EnterInitialization(*sensor.fmu);
        const auto configurations = ConfigureSensorViews(*sensor.fmu, sensor.ports, cosim::Rational(0), collecting_.reporter);
        sensor.fmu->ExitInitializationMode();
    }

    static void StartSource(const LoadedFmu& source) {
        EnterInitialization(*source.fmu);
        source.fmu->ExitInitializationMode();
    }

    [[nodiscard]] std::vector<report::Report> Reports(const report::Severity severity) const {
        std::vector<report::Report> found;
        for (const report::Report& report : collecting_.sink->Reports()) {
            if (report.severity == severity) {
                found.push_back(report);
            }
        }
        return found;
    }

    void ExpectNoProblems() const {
        for (const report::Report& report : collecting_.sink->Reports()) {
            EXPECT_EQ(report.severity, report::Severity::kInfo) << report.source << ": " << report.message;
        }
    }

    test::CollectingReporter collecting_;
    vecosim::test::TempDirectory temp_;
};

TEST_F(OsmpExamplesTest, TheExamplesHaveTheExpectedOsmpPorts) {
    const LoadedFmu source = Load("OSMPDummySource", "source");
    const LoadedFmu sensor = Load("OSMPDummySensor", "sensor");

    EXPECT_EQ(source.Port("OSMPSensorViewOut").kind, OsmpPortKind::kOutput);
    EXPECT_EQ(sensor.Port("OSMPSensorViewIn").kind, OsmpPortKind::kInput);
    EXPECT_EQ(sensor.Port("OSMPSensorDataOut").kind, OsmpPortKind::kOutput);
    EXPECT_EQ(sensor.Port("OSMPSensorViewInConfigRequest").kind, OsmpPortKind::kConfigRequest);
    EXPECT_EQ(sensor.Port("OSMPSensorViewInConfig").kind, OsmpPortKind::kConfig);
    // Built against Vecosim's OSI: no version notices.
    EXPECT_TRUE(collecting_.sink->Reports().empty());
}

TEST_F(OsmpExamplesTest, TheSensorGetsItsRequestedConfigurationBack) {
    const LoadedFmu sensor = Load("OSMPDummySensor", "sensor");
    EnterInitialization(*sensor.fmu);
    constexpr double kNominalRange = 100.0;
    sensor.fmu->SetReal({sensor.Reference("nominalrange")}, {kNominalRange});

    const auto configurations = ConfigureSensorViews(*sensor.fmu, sensor.ports, cosim::Rational(0), collecting_.reporter);
    // The sensor reads the configuration while it leaves the initialization mode.
    sensor.fmu->ExitInitializationMode();

    ASSERT_EQ(configurations.size(), 1U);
    const auto configuration = ParseAs<osi3::SensorViewConfiguration>(configurations.front());
    // The sensor asks for 110 % of its nominal range and an update every 20 ms.
    EXPECT_DOUBLE_EQ(configuration.range(), kNominalRange * 1.1);
    EXPECT_EQ(configuration.update_cycle_time().nanos(), 20000000);
    EXPECT_EQ(configuration.version().version_major(), 3U);
    const auto infos = Reports(report::Severity::kInfo);
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_EQ(infos.front().source, "sensor");
    EXPECT_NE(infos.front().message.find("passed back unchanged"), std::string::npos);
    EXPECT_NE(infos.front().message.find("range 110 m"), std::string::npos) << infos.front().message;
    // The sensor confirmed the configuration: its request mirrors what was set.
    ExpectNoProblems();

    sensor.fmu->Terminate();
}

TEST_F(OsmpExamplesTest, TheSensorDetectsTheObjectsOfTheSource) {
    const LoadedFmu source = Load("OSMPDummySource", "source");
    const LoadedFmu sensor = Load("OSMPDummySensor", "sensor");
    StartSource(source);
    StartSensor(sensor);
    const OsmpPort& sensor_view_out = source.Port("OSMPSensorViewOut");
    const OsmpPort& sensor_view_in = sensor.Port("OSMPSensorViewIn");
    const OsmpPort& sensor_data_out = sensor.Port("OSMPSensorDataOut");

    // Before the first step, the source has no output.
    EXPECT_EQ(ReadOsmpOutput(*source.fmu, sensor_view_out, cosim::Rational(0)), nullptr);

    constexpr std::int64_t kSteps = 50;
    std::vector<cosim::OsiBufferPtr> sensor_views;
    std::vector<cosim::OsiBufferPtr> sensor_data;
    for (std::int64_t step = 0; step < kSteps; ++step) {
        const double time = static_cast<double>(step) * kStepSize;
        const cosim::Rational end_of_step(step + 1, kStepsPerSecond);

        ASSERT_EQ(source.fmu->DoStep(time, kStepSize), StepResult::kOk) << "step " << step;
        const cosim::OsiBufferPtr sensor_view = ReadOsmpOutput(*source.fmu, sensor_view_out, end_of_step);
        ASSERT_NE(sensor_view, nullptr) << "step " << step;

        WriteOsmpInput(*sensor.fmu, sensor_view_in, sensor_view);
        ASSERT_EQ(sensor.fmu->DoStep(time, kStepSize), StepResult::kOk) << "step " << step;
        const cosim::OsiBufferPtr data = ReadOsmpOutput(*sensor.fmu, sensor_data_out, end_of_step);
        ASSERT_NE(data, nullptr) << "step " << step;

        sensor_views.push_back(sensor_view);
        sensor_data.push_back(data);
    }

    // All messages are checked after the run: the FMUs have reused their buffers many times by now, the copies of the
    // engine are untouched.
    for (std::int64_t step = 0; step < kSteps; ++step) {
        const auto index = static_cast<std::size_t>(step);
        EXPECT_EQ(sensor_views.at(index)->Time(), cosim::Rational(step + 1, kStepsPerSecond));
        ExpectSensorDataOfSensorView(ParseAs<osi3::SensorView>(sensor_views.at(index)), ParseAs<osi3::SensorData>(sensor_data.at(index)),
                                     static_cast<double>(step + 1) * kStepSize);
    }
    // The vehicles move: the first and the last sensor view differ in position.
    const auto first = ParseAs<osi3::SensorView>(sensor_views.front());
    const auto last = ParseAs<osi3::SensorView>(sensor_views.back());
    EXPECT_GT(last.global_ground_truth().moving_object(0).base().position().x(), first.global_ground_truth().moving_object(0).base().position().x());
    // The sensor's plain output variable agrees with its message.
    EXPECT_EQ(sensor.fmu->GetInteger({sensor.Reference("count")}).at(0), ParseAs<osi3::SensorData>(sensor_data.back()).moving_object_size());

    source.fmu->Terminate();
    sensor.fmu->Terminate();
    ExpectNoProblems();
}

TEST_F(OsmpExamplesTest, TheSensorToleratesAnEmptyInputAndAHeldInput) {
    const LoadedFmu source = Load("OSMPDummySource", "source");
    const LoadedFmu sensor = Load("OSMPDummySensor", "sensor");
    StartSource(source);
    StartSensor(sensor);
    const OsmpPort& sensor_view_in = sensor.Port("OSMPSensorViewIn");
    const OsmpPort& sensor_data_out = sensor.Port("OSMPSensorDataOut");

    // No message yet: the sensor steps and provides no output.
    WriteOsmpInput(*sensor.fmu, sensor_view_in, nullptr);
    ASSERT_EQ(sensor.fmu->DoStep(0.0, kStepSize), StepResult::kOk);
    EXPECT_EQ(ReadOsmpOutput(*sensor.fmu, sensor_data_out, cosim::Rational(1, kStepsPerSecond)), nullptr);
    EXPECT_FALSE(sensor.fmu->GetBoolean({sensor.Reference("valid")}).at(0));

    // One output of the source, held for two steps of the sensor (hold-last-value): the same buffer is passed twice.
    ASSERT_EQ(source.fmu->DoStep(0.0, kStepSize), StepResult::kOk);
    const cosim::OsiBufferPtr held = ReadOsmpOutput(*source.fmu, source.Port("OSMPSensorViewOut"), cosim::Rational(1, kStepsPerSecond));
    ASSERT_NE(held, nullptr);
    // The source goes on and reuses its buffers; the held copy must not change.
    ASSERT_EQ(source.fmu->DoStep(kStepSize, kStepSize), StepResult::kOk);
    ASSERT_EQ(source.fmu->DoStep(2 * kStepSize, kStepSize), StepResult::kOk);
    std::vector<osi3::SensorData> outputs;
    for (std::int64_t step = 1; step <= 2; ++step) {
        WriteOsmpInput(*sensor.fmu, sensor_view_in, held);
        ASSERT_EQ(sensor.fmu->DoStep(static_cast<double>(step) * kStepSize, kStepSize), StepResult::kOk);
        outputs.push_back(ParseAs<osi3::SensorData>(ReadOsmpOutput(*sensor.fmu, sensor_data_out, cosim::Rational(step + 1, kStepsPerSecond))));
    }
    EXPECT_TRUE(sensor.fmu->GetBoolean({sensor.Reference("valid")}).at(0));

    const auto view = ParseAs<osi3::SensorView>(held);
    EXPECT_NEAR(TimestampOf(view), kStepSize, kTimeTolerance);
    for (const osi3::SensorData& data : outputs) {
        ASSERT_EQ(data.sensor_view_size(), 1);
        EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(data.sensor_view(0), view));
    }
    // Same input, same detections; only the time of the sensor's step differs.
    EXPECT_EQ(outputs.at(0).moving_object_size(), outputs.at(1).moving_object_size());
    EXPECT_LT(TimestampOf(outputs.at(0)), TimestampOf(outputs.at(1)));
    ExpectNoProblems();
}

TEST_F(OsmpExamplesTest, TwoSensorsShareOneSensorView) {
    // Fan-out: both consumers get the address of the same engine-owned buffer.
    const LoadedFmu source = Load("OSMPDummySource", "source");
    const LoadedFmu first = Load("OSMPDummySensor", "first sensor");
    const LoadedFmu second = Load("OSMPDummySensor", "second sensor");
    StartSource(source);
    StartSensor(first);
    StartSensor(second);

    ASSERT_EQ(source.fmu->DoStep(0.0, kStepSize), StepResult::kOk);
    const cosim::Rational end_of_step(1, kStepsPerSecond);
    const cosim::OsiBufferPtr sensor_view = ReadOsmpOutput(*source.fmu, source.Port("OSMPSensorViewOut"), end_of_step);
    std::vector<osi3::SensorData> outputs;
    for (const LoadedFmu* sensor : {&first, &second}) {
        WriteOsmpInput(*sensor->fmu, sensor->Port("OSMPSensorViewIn"), sensor_view);
        ASSERT_EQ(sensor->fmu->DoStep(0.0, kStepSize), StepResult::kOk);
        outputs.push_back(ParseAs<osi3::SensorData>(ReadOsmpOutput(*sensor->fmu, sensor->Port("OSMPSensorDataOut"), end_of_step)));
    }

    EXPECT_GT(outputs.at(0).moving_object_size(), 0);
    EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(outputs.at(0), outputs.at(1)));
    ExpectNoProblems();
}

}  // namespace
}  // namespace vecosim::fmi
