// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_configuration.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <sstream>
#include <utility>

#include "osi_sensorviewconfiguration.pb.h"

#include "osi/osi_version_check.h"

#include <google/protobuf/util/message_differencer.h>

namespace vecosim::fmi {

namespace {

constexpr double kNanosecondsPerSecond = 1e9;

std::optional<osi3::SensorViewConfiguration> Parse(const cosim::OsiBuffer& buffer) {
    // Protobuf takes the size as int; ReadOsmpOutput() and WriteOsmpInput() keep messages below 2 GiB, a chooser may not.
    if (buffer.Size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    osi3::SensorViewConfiguration configuration;
    if (!configuration.ParseFromArray(buffer.Data(), static_cast<int>(buffer.Size()))) {
        return std::nullopt;
    }
    return configuration;
}

// The main values of a configuration, for the log: "range 148.5 m, field of view 3.14 rad x 3.14 rad".
std::string Describe(const osi3::SensorViewConfiguration& configuration) {
    std::ostringstream text;
    const char* separator = "";
    if (configuration.has_range()) {
        text << separator << "range " << configuration.range() << " m";
        separator = ", ";
    }
    if (configuration.has_field_of_view_horizontal() || configuration.has_field_of_view_vertical()) {
        text << separator << "field of view " << configuration.field_of_view_horizontal() << " rad x " << configuration.field_of_view_vertical() << " rad";
        separator = ", ";
    }
    if (configuration.has_update_cycle_time()) {
        const double seconds =
            static_cast<double>(configuration.update_cycle_time().seconds()) + static_cast<double>(configuration.update_cycle_time().nanos()) / kNanosecondsPerSecond;
        text << separator << "update cycle " << seconds << " s";
    }
    return text.str();
}

bool HaveEqualBytes(const cosim::OsiBuffer& lhs, const cosim::OsiBuffer& rhs) {
    return lhs.Size() == rhs.Size() && (lhs.Size() == 0 || std::memcmp(lhs.Data(), rhs.Data(), lhs.Size()) == 0);
}

// Whether the request read back after setting the configuration contains the configuration. An FMU serializes the
// message itself, so equal content may come in other bytes.
bool Confirms(const cosim::OsiBufferPtr& confirmation, const cosim::OsiBuffer& configuration) {
    if (confirmation == nullptr) {
        return false;
    }
    if (HaveEqualBytes(*confirmation, configuration)) {
        return true;
    }
    const auto confirmed = Parse(*confirmation);
    const auto expected = Parse(configuration);
    return confirmed && expected && google::protobuf::util::MessageDifferencer::Equals(*confirmed, *expected);
}

const OsmpPort* FindPort(const std::vector<OsmpPort>& ports, const std::string& name, const OsmpPortKind kind) {
    const auto found = std::find_if(ports.begin(), ports.end(), [&name, kind](const OsmpPort& port) { return port.kind == kind && port.name == name; });
    return found == ports.end() ? nullptr : &*found;
}

// Checks a request (valid message, OSI version) and returns its description for the log; empty if it cannot be read.
std::string CheckRequest(const Fmu& fmu, const OsmpPort& request_port, const cosim::OsiBuffer& request, report::Reporter& reporter) {
    const std::string& source = fmu.InstanceName();
    const auto requested = Parse(request);
    if (!requested) {
        reporter.Submit(report::Report {report::Severity::kWarning, source,
                                        "The value of " + request_port.name + " (" + std::to_string(request.Size()) + " bytes) is not a valid OSI SensorViewConfiguration.",
                                        "The FMU has to provide a serialized osi3::SensorViewConfiguration; ask the FMU's supplier. The value is passed back unchanged."});
        return "";
    }
    if (auto problem = osi::CheckInterfaceVersion(requested->version(), osi::BuiltInOsiVersion(), source, "The sensor view configuration requested with " + request_port.name)) {
        if (problem->severity == report::Severity::kError) {
            throw FmuError(std::move(*problem));
        }
        reporter.Submit(*problem);
    }
    return Describe(*requested);
}

// Whether the FMU confirms a configuration: its request, read again, has to contain it. A request that cannot be read
// at this point is no confirmation either; the configuration is set, so that is no reason to stop.
bool IsConfirmed(Fmu& fmu, const OsmpPort& request_port, const cosim::OsiBuffer& configuration, const cosim::Rational& time, const std::size_t max_message_size) {
    try {
        return Confirms(ReadOsmpOutput(fmu, request_port, time, max_message_size), configuration);
    } catch (const FmuError&) {
        return false;
    }
}

// The handshake of one request port; the configuration that was set is appended to written_ports and configurations.
void ConfigureSensorView(Fmu& fmu, const OsmpPort& request_port, const OsmpPort& config_port, const cosim::Rational& time, report::Reporter& reporter,
                         const SensorViewConfigurationOptions& options, std::vector<const OsmpPort*>& written_ports, std::vector<cosim::OsiBufferPtr>& configurations) {
    const std::string& source = fmu.InstanceName();
    const cosim::OsiBufferPtr request = ReadOsmpOutput(fmu, request_port, time, options.max_message_size);
    if (request == nullptr) {
        reporter.Submit(report::Report {report::Severity::kInfo, source,
                                        "The FMU requests no sensor view configuration with " + request_port.name + "; " + config_port.name + " stays empty.", ""});
        return;
    }
    const std::string requested = CheckRequest(fmu, request_port, *request, reporter);

    cosim::OsiBufferPtr configuration = options.chooser ? options.chooser(request_port, request) : nullptr;
    if (configuration == nullptr || configuration->Size() == 0) {
        configuration = request;
    }
    const bool is_request = HaveEqualBytes(*configuration, *request);
    // Recorded first: if the call fails, the FMU may or may not hold the address already.
    written_ports.push_back(&config_port);
    configurations.push_back(configuration);
    WriteOsmpInput(fmu, config_port, configuration);

    std::string description = requested;
    if (!is_request) {
        const auto chosen = Parse(*configuration);
        description = chosen ? Describe(*chosen) : "";
    }
    reporter.Submit(report::Report {report::Severity::kInfo, source,
                                    "Sensor view configuration " + config_port.name + ": " +
                                        (is_request ? "the FMU's request is passed back unchanged" : "the FMU's request was replaced") +
                                        (description.empty() ? "" : " (" + description + ")") + ".",
                                    ""});

    if (!IsConfirmed(fmu, request_port, *configuration, time, options.max_message_size)) {
        reporter.Submit(report::Report {report::Severity::kWarning, source,
                                        "After " + config_port.name + " was set, " + request_port.name + " does not contain the configuration that was set.",
                                        "By the OSMP specification, the request has to mirror the configuration once it is set; the FMU may not use the configuration. "
                                        "Ask the FMU's supplier."});
    }
}

}  // namespace

std::vector<cosim::OsiBufferPtr> ConfigureSensorViews(Fmu& fmu, const std::vector<OsmpPort>& ports, const cosim::Rational& time, report::Reporter& reporter,
                                                      const SensorViewConfigurationOptions& options) {
    std::vector<const OsmpPort*> written_ports;
    std::vector<cosim::OsiBufferPtr> configurations;
    try {
        for (const OsmpPort& request_port : ports) {
            if (request_port.kind != OsmpPortKind::kConfigRequest) {
                continue;
            }
            const OsmpPort* const config_port = FindPort(ports, ConfigurationPortOfRequest(request_port.name), OsmpPortKind::kConfig);
            if (config_port != nullptr) {
                ConfigureSensorView(fmu, request_port, *config_port, time, reporter, options, written_ports, configurations);
            }
        }
    } catch (...) {
        // The configurations are released with this exception, so the FMU must not keep their addresses.
        for (const OsmpPort* const port : written_ports) {
            try {
                WriteOsmpInput(fmu, *port, nullptr);
            } catch (const FmuError&) {  // NOLINT(bugprone-empty-catch): the first failure is the one to report.
            }
        }
        throw;
    }
    return configurations;
}

std::vector<report::Report> CheckGroundTruthInitPorts(const std::vector<OsmpPort>& ports, const std::string& source) {
    std::vector<report::Report> reports;
    for (const OsmpPort& port : ports) {
        if (port.kind == OsmpPortKind::kGroundTruthInit) {
            reports.push_back(report::Report {report::Severity::kInfo, source,
                                              "The FMU accepts initial ground truth with " + port.name + ", which Vecosim does not provide; the parameter stays empty.", ""});
        }
    }
    return reports;
}

}  // namespace vecosim::fmi
