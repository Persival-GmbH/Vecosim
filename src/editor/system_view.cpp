// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_view.h"

#include <algorithm>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>
#include <vector>

#include "cosim/rational.h"
#include "editor/built_in_interfaces.h"

namespace vecosim::editor {

namespace {

// Significant digits of a rate, e.g. "33.3333" Hz.
constexpr int kRateDigits = 6;

bool IsConnected(const ssp::SsdDocument& document, const std::string& component, const std::string& port) {
    return std::any_of(document.connections.begin(), document.connections.end(), [&](const cosim::ModelConnection& connection) {
        return (connection.from.node == component && connection.from.port == port) || (connection.to.node == component && connection.to.port == port);
    });
}

// The output connected to an input; the first one if there are several (fan-in is an Error anyway).
const cosim::PortRef* ProducerOf(const ssp::SsdDocument& document, const cosim::PortRef& input) {
    const auto found = std::find_if(document.connections.begin(), document.connections.end(),
                                    [&input](const cosim::ModelConnection& connection) { return connection.to.node == input.node && connection.to.port == input.port; });
    return found == document.connections.end() ? nullptr : &found->from;
}

std::string FormatNumber(const double value) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(kRateDigits) << value;
    return text.str();
}

}  // namespace

std::string KindName(const cosim::NodeKind kind) {
    switch (kind) {
        case cosim::NodeKind::kFmu:
            return "FMU";
        case cosim::NodeKind::kVisualizer:
            return "Visualizer";
        case cosim::NodeKind::kTraceWriter:
            return "Trace writer";
        case cosim::NodeKind::kTracePlayer:
            return "Trace player";
    }
    return "FMU";
}

const ssp::SsdComponent* FindComponent(const ssp::SsdDocument& document, const std::string& name) {
    const auto found = std::find_if(document.components.begin(), document.components.end(), [&name](const ssp::SsdComponent& component) { return component.name == name; });
    return found == document.components.end() ? nullptr : &*found;
}

const fmi::FmuInterface* InterfaceOf(const ssp::SsdComponent& component, const InterfaceMap& interfaces) {
    if (component.kind != cosim::NodeKind::kFmu) {
        return nullptr;
    }
    const auto found = interfaces.find(component.source);
    return found == interfaces.end() ? nullptr : found->second.get();
}

std::string PortMessageType(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& port) {
    const ssp::SsdComponent* component = FindComponent(document, port.node);
    if (component == nullptr) {
        return {};
    }
    if (component->kind == cosim::NodeKind::kTracePlayer) {
        // Known from the name of a binary trace; an MCAP channel is only read when the system runs.
        const std::optional<osi::OsiMessageType> type = TracePlayerMessageType(*component);
        return type ? std::string(osi::ToString(*type)) : std::string();
    }
    if (component->kind != cosim::NodeKind::kFmu) {
        // A trace writer or the visualizer shows what it receives from its producer, an FMU or a trace player.
        const cosim::PortRef* producer = ProducerOf(document, port);
        const ssp::SsdComponent* producer_component = producer == nullptr ? nullptr : FindComponent(document, producer->node);
        const bool producer_has_outputs =
            producer_component != nullptr && (producer_component->kind == cosim::NodeKind::kFmu || producer_component->kind == cosim::NodeKind::kTracePlayer);
        return producer_has_outputs ? PortMessageType(document, interfaces, *producer) : std::string();
    }
    const fmi::FmuInterface* fmu_interface = InterfaceOf(*component, interfaces);
    if (fmu_interface == nullptr) {
        return {};
    }
    const auto found = std::find_if(fmu_interface->ports.begin(), fmu_interface->ports.end(), [&port](const fmi::OsmpPort& candidate) { return candidate.name == port.port; });
    return found == fmu_interface->ports.end() ? std::string() : found->message_type;
}

std::optional<std::string> GroundTruthInput(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const InterfaceMap& interfaces) {
    std::vector<std::string> connected;
    for (const auto& port : visualizer.ports) {
        if (port.direction == ssp::PortDirection::kInput && IsConnected(document, visualizer.name, port.name)) {
            connected.push_back(port.name);
        }
    }
    if (connected.empty()) {
        return std::nullopt;
    }
    if (visualizer.ground_truth_input && std::find(connected.begin(), connected.end(), *visualizer.ground_truth_input) != connected.end()) {
        return visualizer.ground_truth_input;
    }
    const auto sensor_view = std::find_if(connected.begin(), connected.end(),
                                          [&](const std::string& input) { return PortMessageType(document, interfaces, cosim::PortRef {visualizer.name, input}) == "SensorView"; });
    return sensor_view != connected.end() ? *sensor_view : connected.front();
}

std::vector<PortView> PortViews(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const InterfaceMap& interfaces) {
    const std::optional<std::string> ground_truth = component.kind == cosim::NodeKind::kVisualizer ? GroundTruthInput(document, component, interfaces) : std::nullopt;
    std::vector<PortView> views;
    views.reserve(component.ports.size());
    for (const auto& port : component.ports) {
        PortView view;
        view.name = port.name;
        view.direction = port.direction;
        view.message_type = PortMessageType(document, interfaces, cosim::PortRef {component.name, port.name});
        view.connected = IsConnected(document, component.name, port.name);
        view.ground_truth = ground_truth == port.name;
        views.push_back(std::move(view));
    }
    return views;
}

std::string RateText(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface) {
    if (component.kind == cosim::NodeKind::kTracePlayer && !component.step_size) {
        return "rate of the trace";
    }
    if (component.kind != cosim::NodeKind::kFmu && component.kind != cosim::NodeKind::kTracePlayer) {
        return "event-driven";
    }
    std::string prefix;
    std::optional<std::string> step = component.step_size;
    if (!step && fmu_interface != nullptr && fmu_interface->default_step_size) {
        step = fmu_interface->default_step_size;
        prefix = "default ";
    }
    if (!step) {
        return "default step size";
    }
    const std::optional<cosim::Rational> period = cosim::Rational::Parse(*step);
    if (!period || period->Numerator() <= 0) {
        return prefix + *step + " s";
    }
    return prefix + *step + " s (" + FrequencyText(*period) + ")";
}

std::string FrequencyText(const cosim::Rational& period) { return FormatNumber(1.0 / period.ToDouble()) + " Hz"; }

}  // namespace vecosim::editor
