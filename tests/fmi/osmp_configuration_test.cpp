// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_configuration.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "osi_sensorviewconfiguration.pb.h"
#include <gtest/gtest.h>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "fake_fmu.h"
#include "fmi/fmu.h"
#include "fmi/osmp_exchange.h"
#include "fmi/osmp_ports.h"
#include "osi/osi_version_check.h"
#include "support/collecting_reporter.h"

namespace vecosim::fmi {
namespace {

using test::FakeFmu;
using test::MakePort;

const cosim::Rational kStartTime(0);
constexpr double kRequestedRange = 148.5;
constexpr double kChosenRange = 100.0;

osi3::SensorViewConfiguration MakeConfiguration(const double range, const std::uint32_t minor_version = osi::BuiltInOsiVersion().minor) {
    osi3::SensorViewConfiguration configuration;
    configuration.mutable_version()->set_version_major(osi::BuiltInOsiVersion().major);
    configuration.mutable_version()->set_version_minor(minor_version);
    configuration.mutable_version()->set_version_patch(0);
    configuration.set_range(range);
    configuration.set_field_of_view_horizontal(3.14);
    configuration.set_field_of_view_vertical(1.57);
    configuration.mutable_update_cycle_time()->set_nanos(20000000);
    return configuration;
}

osi3::SensorViewConfiguration ParseBuffer(const cosim::OsiBuffer& buffer) {
    osi3::SensorViewConfiguration configuration;
    EXPECT_TRUE(configuration.ParseFromArray(buffer.Data(), static_cast<int>(buffer.Size())));
    return configuration;
}

/**
 * A sensor FMU as the OSMP specification describes it: it provides its request in a buffer of its own, which it renews
 * on every read (as OSMPDummySensor does); once a configuration is set, the request mirrors it.
 */
class FakeSensor {
   public:
    explicit FakeSensor(const std::string& index = "")
        : request(MakePort("OSMPSensorViewInConfigRequest" + index, OsmpPortKind::kConfigRequest, 6, "SensorViewConfiguration")),
          config(MakePort("OSMPSensorViewInConfig" + index, OsmpPortKind::kConfig, 9, "SensorViewConfiguration")) {
        fmu.before_get_integer = [this](const std::vector<ValueReference>& references) {
            if (std::find(references.begin(), references.end(), request.value_references[0]) != references.end()) {
                Refresh();
            }
        };
    }

    [[nodiscard]] std::vector<OsmpPort> Ports() const { return {MakePort("OSMPSensorViewIn", OsmpPortKind::kInput, 0), request, config}; }

    FakeFmu fmu {"sensor"};
    OsmpPort request;
    OsmpPort config;
    std::string own_request = MakeConfiguration(kRequestedRange).SerializeAsString();  ///< What the sensor asks for; empty: nothing.
    bool mirrors_configuration = true;                                                 ///< Whether the request follows a set configuration.

   private:
    void Refresh() {
        // A new buffer per read; the previous one is freed, like an FMU that reuses its memory.
        auto renewed = std::make_unique<std::string>(own_request);
        const std::int32_t config_size = fmu.SizeOf(config);
        if (mirrors_configuration && config_size > 0) {
            osi3::SensorViewConfiguration set;
            EXPECT_TRUE(set.ParseFromArray(fmu.AddressOf(config), config_size));
            // Serialized anew with a field in another order of setting: equal content, not necessarily equal bytes.
            *renewed = set.SerializeAsString();
        }
        buffer_ = std::move(renewed);
        if (buffer_->empty()) {
            fmu.ProvideRaw(request, 0, 0, 0);
        } else {
            fmu.Provide(request, buffer_->data(), static_cast<std::int32_t>(buffer_->size()));
        }
    }

    std::unique_ptr<std::string> buffer_;
};

class ConfigureSensorViewsTest : public ::testing::Test {
   protected:
    [[nodiscard]] std::vector<report::Report> Reports(const report::Severity severity) const {
        std::vector<report::Report> found;
        for (const report::Report& report : collecting_.sink->Reports()) {
            if (report.severity == severity) {
                found.push_back(report);
            }
        }
        return found;
    }

    vecosim::test::CollectingReporter collecting_;
};

TEST_F(ConfigureSensorViewsTest, PassesTheRequestBackUnchanged) {
    FakeSensor sensor;

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    ASSERT_EQ(configurations.size(), 1U);
    ASSERT_NE(configurations.front(), nullptr);
    EXPECT_DOUBLE_EQ(ParseBuffer(*configurations.front()).range(), kRequestedRange);
    EXPECT_EQ(configurations.front()->Time(), kStartTime);
    // The FMU got the address of the engine's copy, not of its own request buffer.
    EXPECT_EQ(sensor.fmu.AddressOf(sensor.config), static_cast<const void*>(configurations.front()->Data()));
    EXPECT_EQ(static_cast<std::size_t>(sensor.fmu.SizeOf(sensor.config)), configurations.front()->Size());
}

TEST_F(ConfigureSensorViewsTest, ReadsTheRequestThenSetsTheConfigurationThenReadsTheRequestAgain) {
    FakeSensor sensor;

    static_cast<void>(ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter));

    ASSERT_EQ(sensor.fmu.calls.size(), 3U);
    EXPECT_FALSE(sensor.fmu.calls.at(0).is_set);
    EXPECT_EQ(sensor.fmu.calls.at(0).references, (std::vector<ValueReference> {6, 7, 8}));
    EXPECT_TRUE(sensor.fmu.calls.at(1).is_set);
    EXPECT_EQ(sensor.fmu.calls.at(1).references, (std::vector<ValueReference> {9, 10, 11}));
    EXPECT_FALSE(sensor.fmu.calls.at(2).is_set);
    EXPECT_EQ(sensor.fmu.calls.at(2).references, (std::vector<ValueReference> {6, 7, 8}));
}

TEST_F(ConfigureSensorViewsTest, ReportsTheConfigurationAsInfo) {
    FakeSensor sensor;

    static_cast<void>(ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter));

    const auto infos = Reports(report::Severity::kInfo);
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_EQ(infos.front().source, "sensor");
    EXPECT_NE(infos.front().message.find("OSMPSensorViewInConfig"), std::string::npos);
    EXPECT_NE(infos.front().message.find("passed back unchanged"), std::string::npos);
    EXPECT_NE(infos.front().message.find("range 148.5 m"), std::string::npos) << infos.front().message;
    EXPECT_NE(infos.front().message.find("update cycle 0.02 s"), std::string::npos) << infos.front().message;
    EXPECT_TRUE(Reports(report::Severity::kWarning).empty());
    EXPECT_TRUE(Reports(report::Severity::kError).empty());
}

TEST_F(ConfigureSensorViewsTest, TheConfigurationOutlivesTheRequestBufferOfTheFmu) {
    auto sensor = std::make_unique<FakeSensor>();

    const auto configurations = ConfigureSensorViews(sensor->fmu, sensor->Ports(), kStartTime, collecting_.reporter);
    sensor.reset();

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_DOUBLE_EQ(ParseBuffer(*configurations.front()).range(), kRequestedRange);
}

TEST_F(ConfigureSensorViewsTest, SetsNothingIfTheFmuRequestsNothing) {
    FakeSensor sensor;
    sensor.own_request.clear();

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    EXPECT_TRUE(configurations.empty());
    ASSERT_EQ(sensor.fmu.calls.size(), 1U);
    EXPECT_FALSE(sensor.fmu.calls.front().is_set);
    const auto infos = Reports(report::Severity::kInfo);
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_NE(infos.front().message.find("requests no sensor view configuration"), std::string::npos);
}

TEST_F(ConfigureSensorViewsTest, AChooserCanReplaceTheRequest) {
    FakeSensor sensor;
    const std::string chosen = MakeConfiguration(kChosenRange).SerializeAsString();
    SensorViewConfigurationOptions options;
    std::string seen_port;
    double seen_range = 0.0;
    options.chooser = [&](const OsmpPort& request_port, const cosim::OsiBufferPtr& request) {
        seen_port = request_port.name;
        seen_range = ParseBuffer(*request).range();
        return cosim::OsiBuffer::CopyOf(chosen.data(), chosen.size(), kStartTime);
    };

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter, options);

    EXPECT_EQ(seen_port, "OSMPSensorViewInConfigRequest");
    EXPECT_DOUBLE_EQ(seen_range, kRequestedRange);
    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_DOUBLE_EQ(ParseBuffer(*configurations.front()).range(), kChosenRange);
    EXPECT_EQ(sensor.fmu.AddressOf(sensor.config), static_cast<const void*>(configurations.front()->Data()));
    const auto infos = Reports(report::Severity::kInfo);
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_NE(infos.front().message.find("replaced"), std::string::npos);
    EXPECT_NE(infos.front().message.find("range 100 m"), std::string::npos) << infos.front().message;
    EXPECT_TRUE(Reports(report::Severity::kWarning).empty());
}

TEST_F(ConfigureSensorViewsTest, AChooserReturningNothingKeepsTheRequest) {
    FakeSensor sensor;
    SensorViewConfigurationOptions options;
    options.chooser = [](const OsmpPort& /*request_port*/, const cosim::OsiBufferPtr& /*request*/) { return cosim::OsiBufferPtr(); };

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter, options);

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_DOUBLE_EQ(ParseBuffer(*configurations.front()).range(), kRequestedRange);
}

TEST_F(ConfigureSensorViewsTest, AChooserReturningAnEmptyMessageKeepsTheRequest) {
    FakeSensor sensor;
    SensorViewConfigurationOptions options;
    options.chooser = [](const OsmpPort& /*request_port*/, const cosim::OsiBufferPtr& /*request*/) { return cosim::OsiBuffer::CopyOf(nullptr, 0, kStartTime); };

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter, options);

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_DOUBLE_EQ(ParseBuffer(*configurations.front()).range(), kRequestedRange);
    EXPECT_GT(sensor.fmu.SizeOf(sensor.config), 0);
}

TEST_F(ConfigureSensorViewsTest, WarnsIfTheRequestCannotBeReadAfterTheConfigurationIsSet) {
    FakeSensor sensor;
    int reads = 0;
    const auto refresh = sensor.fmu.before_get_integer;
    sensor.fmu.before_get_integer = [&](const std::vector<ValueReference>& references) {
        refresh(references);
        if (++reads == 2) {
            sensor.fmu.ProvideRaw(sensor.request, 1, 0, -1);
        }
    };

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    EXPECT_EQ(configurations.size(), 1U);
    EXPECT_GT(sensor.fmu.SizeOf(sensor.config), 0);
    const auto warnings = Reports(report::Severity::kWarning);
    ASSERT_EQ(warnings.size(), 1U);
    EXPECT_NE(warnings.front().message.find("does not contain the configuration"), std::string::npos);
}

TEST_F(ConfigureSensorViewsTest, ResetsTheConfigurationsIfALaterRequestFails) {
    // Two sensor view inputs: the first is configured, the request of the second is invalid. The configuration of the
    // first is released with the exception, so the FMU must not keep its address.
    FakeSensor sensor("[1]");
    const OsmpPort second_request = MakePort("OSMPSensorViewInConfigRequest[2]", OsmpPortKind::kConfigRequest, 40, "SensorViewConfiguration");
    const OsmpPort second_config = MakePort("OSMPSensorViewInConfig[2]", OsmpPortKind::kConfig, 43, "SensorViewConfiguration");
    sensor.fmu.ProvideRaw(second_request, 1, 0, -1);
    std::vector<OsmpPort> ports = sensor.Ports();
    ports.push_back(second_request);
    ports.push_back(second_config);

    EXPECT_THROW(static_cast<void>(ConfigureSensorViews(sensor.fmu, ports, kStartTime, collecting_.reporter)), FmuError);

    EXPECT_EQ(sensor.fmu.AddressOf(sensor.config), nullptr);
    EXPECT_EQ(sensor.fmu.SizeOf(sensor.config), 0);
}

TEST_F(ConfigureSensorViewsTest, WarnsIfTheFmuDoesNotConfirmTheConfiguration) {
    FakeSensor sensor;
    sensor.mirrors_configuration = false;
    const std::string chosen = MakeConfiguration(kChosenRange).SerializeAsString();
    SensorViewConfigurationOptions options;
    options.chooser = [&](const OsmpPort& /*request_port*/, const cosim::OsiBufferPtr& /*request*/) { return cosim::OsiBuffer::CopyOf(chosen.data(), chosen.size(), kStartTime); };

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter, options);

    EXPECT_EQ(configurations.size(), 1U);
    const auto warnings = Reports(report::Severity::kWarning);
    ASSERT_EQ(warnings.size(), 1U);
    EXPECT_EQ(warnings.front().source, "sensor");
    EXPECT_NE(warnings.front().message.find("does not contain the configuration"), std::string::npos);
    EXPECT_FALSE(warnings.front().hint.empty());
}

TEST_F(ConfigureSensorViewsTest, PassesBackARequestThatIsNoValidMessageWithAWarning) {
    FakeSensor sensor;
    // A length-delimited field that claims more bytes than follow.
    sensor.own_request = std::string("\x0A\x7F\x01", 3);
    sensor.mirrors_configuration = false;

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_EQ(configurations.front()->Size(), 3U);
    const auto warnings = Reports(report::Severity::kWarning);
    ASSERT_EQ(warnings.size(), 1U);
    EXPECT_NE(warnings.front().message.find("not a valid OSI SensorViewConfiguration"), std::string::npos);
    EXPECT_FALSE(warnings.front().hint.empty());
}

TEST_F(ConfigureSensorViewsTest, AcceptsARequestOfAnOlderMinorVersionWithAnInfo) {
    FakeSensor sensor;
    sensor.own_request = MakeConfiguration(kRequestedRange, osi::BuiltInOsiVersion().minor - 1).SerializeAsString();

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    EXPECT_EQ(configurations.size(), 1U);
    const auto infos = Reports(report::Severity::kInfo);
    ASSERT_EQ(infos.size(), 2U);
    EXPECT_NE(infos.front().message.find("older OSI version"), std::string::npos);
    EXPECT_TRUE(Reports(report::Severity::kWarning).empty());
}

TEST_F(ConfigureSensorViewsTest, KeepsUnknownFieldsOfANewerMinorVersion) {
    // a request of a newer OSI version may carry fields this build does not know; they are passed back as they
    // are, because the bytes are never re-serialized.
    FakeSensor sensor;
    osi3::SensorViewConfiguration newer = MakeConfiguration(kRequestedRange, osi::BuiltInOsiVersion().minor + 1);
    constexpr int kUnknownField = 1000;
    osi3::SensorViewConfiguration::GetReflection()->MutableUnknownFields(&newer)->AddVarint(kUnknownField, 42);
    sensor.own_request = newer.SerializeAsString();

    const auto configurations = ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter);

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_EQ(std::string(static_cast<const char*>(sensor.fmu.AddressOf(sensor.config)), configurations.front()->Size()), sensor.own_request);
    const auto warnings = Reports(report::Severity::kWarning);
    ASSERT_EQ(warnings.size(), 1U);
    EXPECT_NE(warnings.front().message.find("newer OSI version"), std::string::npos);
}

TEST_F(ConfigureSensorViewsTest, RejectsARequestOfAnotherMajorVersion) {
    FakeSensor sensor;
    osi3::SensorViewConfiguration other = MakeConfiguration(kRequestedRange);
    other.mutable_version()->set_version_major(osi::BuiltInOsiVersion().major + 1);
    sensor.own_request = other.SerializeAsString();

    try {
        static_cast<void>(ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter));
        FAIL() << "expected an FmuError";
    } catch (const FmuError& error) {
        EXPECT_EQ(error.Report().severity, report::Severity::kError);
        EXPECT_EQ(error.Report().source, "sensor");
        EXPECT_NE(error.Report().message.find("OSMPSensorViewInConfigRequest"), std::string::npos);
        EXPECT_FALSE(error.Report().hint.empty());
    }
    // Nothing was set.
    EXPECT_EQ(sensor.fmu.calls.size(), 1U);
}

TEST_F(ConfigureSensorViewsTest, RejectsAnInvalidRequestOfTheFmu) {
    FakeSensor sensor;
    sensor.fmu.before_get_integer = [&sensor](const std::vector<ValueReference>& /*references*/) { sensor.fmu.ProvideRaw(sensor.request, 1, 0, -1); };

    EXPECT_THROW(static_cast<void>(ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter)), FmuError);
    EXPECT_EQ(sensor.fmu.calls.size(), 1U);
}

TEST_F(ConfigureSensorViewsTest, AppliesTheSizeLimitToTheRequest) {
    FakeSensor sensor;
    SensorViewConfigurationOptions options;
    options.max_message_size = 4;

    EXPECT_THROW(static_cast<void>(ConfigureSensorViews(sensor.fmu, sensor.Ports(), kStartTime, collecting_.reporter, options)), FmuError);
}

TEST_F(ConfigureSensorViewsTest, SkipsARequestWithoutItsConfigurationPort) {
    FakeSensor sensor;

    const auto configurations = ConfigureSensorViews(sensor.fmu, {sensor.request}, kStartTime, collecting_.reporter);

    EXPECT_TRUE(configurations.empty());
    EXPECT_TRUE(sensor.fmu.calls.empty());
    EXPECT_TRUE(collecting_.sink->Reports().empty());
}

TEST_F(ConfigureSensorViewsTest, DoesNothingForAnFmuWithoutConfigurationPorts) {
    FakeFmu source("source");

    const auto configurations = ConfigureSensorViews(source, {MakePort("OSMPSensorViewOut", OsmpPortKind::kOutput, 0)}, kStartTime, collecting_.reporter);

    EXPECT_TRUE(configurations.empty());
    EXPECT_TRUE(source.calls.empty());
}

TEST_F(ConfigureSensorViewsTest, PairsIndexedRequestsWithTheirConfigurations) {
    FakeSensor sensor("[2]");
    std::vector<OsmpPort> ports = sensor.Ports();
    // A configuration of another index must not be taken.
    ports.insert(ports.begin(), MakePort("OSMPSensorViewInConfig[1]", OsmpPortKind::kConfig, 30, "SensorViewConfiguration"));

    const auto configurations = ConfigureSensorViews(sensor.fmu, ports, kStartTime, collecting_.reporter);

    ASSERT_EQ(configurations.size(), 1U);
    EXPECT_EQ(sensor.fmu.AddressOf(sensor.config), static_cast<const void*>(configurations.front()->Data()));
    EXPECT_EQ(sensor.fmu.integers.count(30), 0U);
}

TEST(CheckGroundTruthInitPortsTest, ReportsEveryGroundTruthInitPortAsInfo) {
    const std::vector<OsmpPort> ports {MakePort("OSMPSensorViewIn", OsmpPortKind::kInput, 0), MakePort("OSMPGroundTruthInit", OsmpPortKind::kGroundTruthInit, 3, "GroundTruth")};

    const auto reports = CheckGroundTruthInitPorts(ports, "sensor");

    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports.front().severity, report::Severity::kInfo);
    EXPECT_EQ(reports.front().source, "sensor");
    EXPECT_NE(reports.front().message.find("OSMPGroundTruthInit"), std::string::npos);
    EXPECT_TRUE(CheckGroundTruthInitPorts({ports.front()}, "sensor").empty());
}

}  // namespace
}  // namespace vecosim::fmi
