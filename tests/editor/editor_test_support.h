// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_EDITOR_EDITOR_TEST_SUPPORT_H_
#define VECOSIM_TESTS_EDITOR_EDITOR_TEST_SUPPORT_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fmi/fmu_interface.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor::test {

/// An FMU component with OSMP ports given as (name, direction).
inline ssp::SsdComponent FmuComponent(std::string name, std::string source, std::vector<ssp::SsdPort> ports, std::optional<ssp::SsdGeometry> geometry = std::nullopt) {
    ssp::SsdComponent component;
    component.name = std::move(name);
    component.kind = cosim::NodeKind::kFmu;
    component.source = std::move(source);
    component.ports = std::move(ports);
    component.geometry = std::move(geometry);
    return component;
}

/// A built-in component.
inline ssp::SsdComponent BuiltIn(std::string name, const cosim::NodeKind kind, std::vector<ssp::SsdPort> ports) {
    ssp::SsdComponent component;
    component.name = std::move(name);
    component.kind = kind;
    component.ports = std::move(ports);
    return component;
}

inline ssp::SsdPort In(std::string name) { return ssp::SsdPort {std::move(name), ssp::PortDirection::kInput}; }

inline ssp::SsdPort Out(std::string name) { return ssp::SsdPort {std::move(name), ssp::PortDirection::kOutput}; }

inline cosim::ModelConnection Link(std::string from, std::string from_port, std::string to, std::string to_port) {
    return cosim::ModelConnection {cosim::PortRef {std::move(from), std::move(from_port)}, cosim::PortRef {std::move(to), std::move(to_port)}};
}

/// An interface with OSMP ports given as (name, kind, message type).
inline std::shared_ptr<const fmi::FmuInterface> Interface(std::vector<fmi::OsmpPort> ports, std::vector<fmi::ParameterInfo> parameters = {}) {
    auto fmu_interface = std::make_shared<fmi::FmuInterface>();
    fmu_interface->ports = std::move(ports);
    fmu_interface->parameters = std::move(parameters);
    return fmu_interface;
}

inline fmi::OsmpPort Port(std::string name, const fmi::OsmpPortKind kind, std::string message_type) {
    fmi::OsmpPort port;
    port.name = std::move(name);
    port.kind = kind;
    port.message_type = std::move(message_type);
    return port;
}

/// esmini (SensorView out) -> lidar (SensorView in, SensorData out) -> visualizer "view" with both streams.
inline ssp::SsdDocument EsminiLidarView() {
    ssp::SsdDocument document;
    document.name = "esmini-lidar";
    document.components = {FmuComponent("esmini", "/fmus/esmini.fmu", {Out("OSMPSensorViewOut")}),
                           FmuComponent("lidar", "/fmus/lidar.fmu", {In("OSMPSensorViewIn"), Out("OSMPSensorDataOut")}),
                           BuiltIn("view", cosim::NodeKind::kVisualizer, {In("OSMPIn[1]"), In("OSMPIn[2]")})};
    document.connections = {Link("esmini", "OSMPSensorViewOut", "lidar", "OSMPSensorViewIn"), Link("lidar", "OSMPSensorDataOut", "view", "OSMPIn[1]"),
                            Link("esmini", "OSMPSensorViewOut", "view", "OSMPIn[2]")};
    return document;
}

}  // namespace vecosim::editor::test

#endif  // VECOSIM_TESTS_EDITOR_EDITOR_TEST_SUPPORT_H_
