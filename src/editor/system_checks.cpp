// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_checks.h"

#include <algorithm>
#include <map>
#include <utility>

#include "editor/built_in_interfaces.h"
#include "editor/system_edits.h"
#include "fmi/known_fmus.h"

namespace vecosim::editor {

namespace {

std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

std::string PortText(const cosim::PortRef& port) { return Quoted(port.node) + "." + port.port; }

const ssp::SsdPort* FindPort(const ssp::SsdComponent& component, const std::string& name) {
    const auto found = std::find_if(component.ports.begin(), component.ports.end(), [&name](const ssp::SsdPort& port) { return port.name == name; });
    return found == component.ports.end() ? nullptr : &*found;
}

const fmi::OsmpPort* FindInterfacePort(const fmi::FmuInterface& fmu_interface, const std::string& name) {
    const auto found = std::find_if(fmu_interface.ports.begin(), fmu_interface.ports.end(), [&name](const fmi::OsmpPort& port) { return port.name == name; });
    return found == fmu_interface.ports.end() ? nullptr : &*found;
}

// The message type an FMU declares for a port, possibly empty; no value if it is not known (a built-in node, an
// interface not read yet, or a port the interface does not have).
std::optional<std::string> DeclaredType(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& port) {
    const ssp::SsdComponent* component = FindComponent(document, port.node);
    if (component != nullptr && component->kind == cosim::NodeKind::kTracePlayer) {
        const std::optional<osi::OsiMessageType> type = TracePlayerMessageType(*component);
        return type ? std::optional<std::string>(std::string(osi::ToString(*type))) : std::nullopt;
    }
    const fmi::FmuInterface* fmu_interface = component == nullptr ? nullptr : InterfaceOf(*component, interfaces);
    const fmi::OsmpPort* declared = fmu_interface == nullptr ? nullptr : FindInterfacePort(*fmu_interface, port.port);
    return declared == nullptr ? std::nullopt : std::optional<std::string>(declared->message_type);
}

// Why the message type of the output does not fit the input; empty if it fits or is not known.
std::string TypeProblem(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from, const cosim::PortRef& to) {
    const ssp::SsdComponent* consumer = FindComponent(document, to.node);
    const std::optional<std::string> from_type = DeclaredType(document, interfaces, from);
    if (consumer == nullptr || !from_type) {
        return {};
    }
    switch (consumer->kind) {
        case cosim::NodeKind::kFmu: {
            const std::optional<std::string> to_type = DeclaredType(document, interfaces, to);
            if (to_type && !to_type->empty() && !from_type->empty() && *to_type != *from_type) {
                return *from_type + " cannot feed a " + *to_type + " input.";
            }
            return {};
        }
        case cosim::NodeKind::kVisualizer:
            if (AcceptsMessageType(cosim::NodeKind::kVisualizer, *from_type)) {
                return {};
            }
            return (from_type->empty() ? std::string("The output declares no OSI message type") : "The output sends " + *from_type + " messages") +
                   "; the visualizer shows GroundTruth, SensorView and SensorData only.";
        case cosim::NodeKind::kTraceWriter:
            if (AcceptsMessageType(cosim::NodeKind::kTraceWriter, *from_type)) {
                return {};
            }
            return (from_type->empty() ? std::string("The output declares no OSI message type") : "The output's message type " + Quoted(*from_type) + " is unknown") +
                   "; the trace writer records OSI messages of a known type.";
        case cosim::NodeKind::kTracePlayer:
            return "a trace player has no inputs.";
    }
    return {};
}

bool IsConnected(const ssp::SsdDocument& document, const std::string& component, const std::string& port) {
    return std::any_of(document.connections.begin(), document.connections.end(), [&](const ssp::SsdConnection& connection) {
        return (connection.from.node == component && connection.from.port == port) || (connection.to.node == component && connection.to.port == port);
    });
}

ConnectCheck Refused(std::string reason) { return ConnectCheck {false, std::move(reason), std::nullopt, false}; }

// Whether an SSD parameter type can set a variable of the FMU type.
bool Fits(const ssp::ParameterType type, const fmi::VariableType variable) {
    switch (type) {
        case ssp::ParameterType::kReal:
            return variable == fmi::VariableType::kReal;
        case ssp::ParameterType::kInteger:
            return variable == fmi::VariableType::kInteger || variable == fmi::VariableType::kEnumeration;
        case ssp::ParameterType::kBoolean:
            return variable == fmi::VariableType::kBoolean;
        case ssp::ParameterType::kString:
            break;
    }
    return variable == fmi::VariableType::kString;
}

const char* VariableTypeName(const fmi::VariableType type) {
    switch (type) {
        case fmi::VariableType::kReal:
            return "Real";
        case fmi::VariableType::kInteger:
            return "Integer";
        case fmi::VariableType::kBoolean:
            return "Boolean";
        case fmi::VariableType::kString:
            return "String";
        case fmi::VariableType::kEnumeration:
            return "Enumeration";
    }
    return "unknown";
}

/// The checks of CheckSystem() that need the FMU interfaces.
class SystemChecker {
   public:
    SystemChecker(const ssp::SsdDocument& document, const InterfaceMap& interfaces, std::string source)
        : document_(&document), interfaces_(&interfaces), source_(std::move(source)) {}

    std::vector<ssp::ValidationIssue> Run() {
        issues_ = ssp::ValidateDocumentIssues(*document_, source_);
        for (std::size_t index = 0; index < document_->connections.size(); ++index) {
            const ssp::SsdConnection& connection = document_->connections[index];
            const std::string problem = TypeProblem(*document_, *interfaces_, connection.from, connection.to);
            if (!problem.empty()) {
                Add(report::Severity::kError, {}, {}, {}, index, "The connection " + PortText(connection.from) + " -> " + PortText(connection.to) + " does not fit: " + problem,
                    "Connect an output whose message type the input accepts, or remove the connection.");
            }
        }
        std::map<std::string, std::size_t> instances;
        bool has_visualizer = false;
        for (const ssp::SsdComponent& component : document_->components) {
            has_visualizer = has_visualizer || component.kind == cosim::NodeKind::kVisualizer;
            if (component.kind == cosim::NodeKind::kTraceWriter) {
                CheckTraceWriter(component);
            }
            if (component.kind == cosim::NodeKind::kTracePlayer) {
                CheckTracePlayer(component);
            }
            if (component.kind != cosim::NodeKind::kFmu) {
                continue;
            }
            CheckInputs(component);
            const fmi::FmuInterface* fmu_interface = InterfaceOf(component, *interfaces_);
            if (fmu_interface == nullptr) {
                continue;
            }
            // An FMU that cannot run (e.g. FMI 3.0, whose ports are not read) has its own Error; its ports and
            // parameters are not compared then.
            const bool can_run = std::none_of(fmu_interface->problems.begin(), fmu_interface->problems.end(),
                                              [](const report::Report& problem) { return problem.severity == report::Severity::kError; });
            if (can_run) {
                CheckPorts(component, *fmu_interface);
                CheckParameters(component, *fmu_interface);
                CheckKnownFmu(component, *fmu_interface);
            }
            if (fmu_interface->instantiate_once_per_process && ++instances[component.source] == 2) {
                Add(report::Severity::kError, component.name, {}, {}, std::nullopt,
                    "The FMU of " + Quoted(component.name) + " can be instantiated only once per process, but the system uses it more than once.",
                    "Remove all components of this FMU but one.");
            }
        }
        if (!has_visualizer && !document_->components.empty()) {
            Add(report::Severity::kInfo, {}, {}, {}, std::nullopt, "The system has no visualizer, so a run shows nothing.",
                "Add a visualizer and connect the streams to show, or record them with trace writers.");
        }
        return std::move(issues_);
    }

   private:
    void Add(const report::Severity severity, std::string component, std::string port, std::string parameter, const std::optional<std::size_t> connection, std::string message,
             std::string hint) {
        issues_.push_back(ssp::ValidationIssue {report::Report {severity, source_, std::move(message), std::move(hint)}, std::move(component), std::move(port),
                                                std::move(parameter), connection});
    }

    void CheckInputs(const ssp::SsdComponent& component) {
        for (const ssp::SsdPort& port : component.ports) {
            if (port.direction != ssp::PortDirection::kInput || ssp::IsConfigurationPort(port.name) || IsConnected(*document_, component.name, port.name)) {
                continue;
            }
            // A closed-loop input (TrafficUpdate, TrafficCommandUpdate) is optional; the type is known once the
            // FMU's interface is read.
            const std::optional<std::string> type = DeclaredType(*document_, *interfaces_, cosim::PortRef {component.name, port.name});
            if (type && fmi::IsOptionalInputType(*type)) {
                Add(report::Severity::kInfo, component.name, port.name, {}, std::nullopt,
                    "The input " + port.name + " of " + Quoted(component.name) + " is not connected; it is optional (" + *type + ", closed loop).",
                    "Connect an output to it to close the loop.");
            } else {
                Add(report::Severity::kWarning, component.name, port.name, {}, std::nullopt,
                    "The input " + port.name + " of " + Quoted(component.name) + " is not connected; the FMU receives empty input there.",
                    "Connect an output to the input, unless the FMU works without it.");
            }
        }
    }

    // The parameters of FMUs Vecosim knows, e.g. esmini without a scenario.
    void CheckKnownFmu(const ssp::SsdComponent& component, const fmi::FmuInterface& fmu_interface) {
        const auto value_of = [&component, &fmu_interface](const std::string_view name) -> std::optional<std::string> {
            const auto info = std::find_if(fmu_interface.parameters.begin(), fmu_interface.parameters.end(),
                                           [name](const fmi::ParameterInfo& candidate) { return candidate.name == name && candidate.type == fmi::VariableType::kString; });
            if (info == fmu_interface.parameters.end()) {
                return std::nullopt;
            }
            const auto set = std::find_if(component.parameters.begin(), component.parameters.end(),
                                          [name](const ssp::SsdParameter& parameter) { return parameter.name == name && parameter.type == ssp::ParameterType::kString; });
            return set != component.parameters.end() ? set->value : info->start.value_or("");
        };
        for (fmi::KnownFmuProblem& problem : fmi::CheckKnownFmuParameters(fmu_interface.model_name, value_of)) {
            Add(problem.severity, component.name, {}, std::move(problem.parameter), std::nullopt, Quoted(component.name) + ": " + problem.message, std::move(problem.hint));
        }
    }

    void CheckTraceWriter(const ssp::SsdComponent& writer) {
        const bool connected = std::any_of(document_->connections.begin(), document_->connections.end(),
                                           [&writer](const ssp::SsdConnection& connection) { return connection.to.node == writer.name; });
        if (!connected) {
            Add(report::Severity::kWarning, writer.name, std::string(ssp::kTraceWriterInput), {}, std::nullopt,
                "The trace writer " + Quoted(writer.name) + " records nothing: its input is not connected.",
                "Connect the output to record to its input " + std::string(ssp::kTraceWriterInput) + ", or remove the trace writer.");
        }
        // without a folder the engine cannot write the trace; said here, so that Run refuses the system with a
        // hint instead of the engine failing after its start.
        const auto folder =
            std::find_if(writer.parameters.begin(), writer.parameters.end(), [](const ssp::SsdParameter& parameter) { return parameter.name == ssp::kTraceWriterOutputFolder; });
        if (folder == writer.parameters.end() || folder->value.empty()) {
            Add(report::Severity::kError, writer.name, {}, std::string(ssp::kTraceWriterOutputFolder), std::nullopt,
                "The trace writer " + Quoted(writer.name) + " has no output folder.", "Select the trace writer and choose its output folder in the properties panel.");
        }
        if (!TraceWriterFormat(writer)) {
            Add(report::Severity::kError, writer.name, {}, std::string(ssp::kTraceWriterFormat), std::nullopt,
                "The trace writer " + Quoted(writer.name) + " has an unknown file format.",
                "Select the trace writer and choose its format (.osi or .mcap) in the properties panel.");
        }
    }

    void CheckTracePlayer(const ssp::SsdComponent& player) {
        const bool connected = std::any_of(document_->connections.begin(), document_->connections.end(),
                                           [&player](const ssp::SsdConnection& connection) { return connection.from.node == player.name; });
        if (!connected) {
            Add(report::Severity::kWarning, player.name, std::string(ssp::kTracePlayerOutput), {}, std::nullopt,
                "The trace player " + Quoted(player.name) + " plays to nobody: its output is not connected.",
                "Connect its output " + std::string(ssp::kTracePlayerOutput) + " to an input, a trace writer or the visualizer, or remove the trace player.");
        }
        // said here, so that Run refuses the system with a hint instead of the engine failing after its start.
        if (const std::optional<std::string> problem = TraceFileProblem(player)) {
            Add(report::Severity::kError, player.name, {}, std::string(ssp::kTracePlayerTraceFile), std::nullopt, "The trace player " + Quoted(player.name) + " " + *problem + ".",
                "Select the trace player and choose an OSI trace file (.osi or .mcap) as its trace_file in the properties panel.");
        }
    }

    void CheckPorts(const ssp::SsdComponent& component, const fmi::FmuInterface& fmu_interface) {
        for (const ssp::SsdPort& port : component.ports) {
            if (FindInterfacePort(fmu_interface, port.name) != nullptr) {
                continue;
            }
            const bool connected = IsConnected(*document_, component.name, port.name);
            Add(connected ? report::Severity::kError : report::Severity::kWarning, component.name, port.name, {}, std::nullopt,
                "The FMU of " + Quoted(component.name) + " has no OSMP port " + port.name + ".",
                connected ? "Update the node from its FMU (Update Node in its menu or properties) and connect its current ports, or use the FMU the system was made for."
                          : "Update the node from its FMU (Update Node in its menu or properties) to remove the port.");
        }
        const InterfaceDiff diff = CompareInterface(*document_, component.name, fmu_interface);
        if (!diff.added.empty()) {
            std::string names;
            for (const ssp::SsdPort& port : diff.added) {
                names += (names.empty() ? "" : ", ") + port.name;
            }
            Add(report::Severity::kWarning, component.name, {}, {}, std::nullopt, "The FMU of " + Quoted(component.name) + " has ports the node does not show: " + names + ".",
                "Update the node from its FMU (Update Node in its menu or properties) to show them.");
        }
    }

    void CheckParameters(const ssp::SsdComponent& component, const fmi::FmuInterface& fmu_interface) {
        for (const ssp::SsdParameter& parameter : component.parameters) {
            const auto found = std::find_if(fmu_interface.parameters.begin(), fmu_interface.parameters.end(),
                                            [&parameter](const fmi::ParameterInfo& info) { return info.name == parameter.name; });
            if (found == fmu_interface.parameters.end()) {
                Add(report::Severity::kWarning, component.name, {}, parameter.name, std::nullopt,
                    "The FMU of " + Quoted(component.name) + " has no parameter " + Quoted(parameter.name) + ".",
                    "Remove the value, or correct the name to one of the FMU's parameters; it is only valid if it sets an input of the FMU.");
            } else if (!Fits(parameter.type, found->type)) {
                Add(report::Severity::kError, component.name, {}, parameter.name, std::nullopt,
                    "The value of " + Quoted(parameter.name) + " of " + Quoted(component.name) + " does not match the type " + VariableTypeName(found->type) +
                        " of the FMU's parameter.",
                    std::string("Give the parameter a value of type ") + VariableTypeName(found->type) + ".");
            }
        }
    }

    const ssp::SsdDocument* document_;
    const InterfaceMap* interfaces_;
    std::string source_;
    std::vector<ssp::ValidationIssue> issues_;
};

}  // namespace

std::string FreeVisualizerInput(const ssp::SsdComponent& visualizer) {
    for (std::size_t index = visualizer.ports.size();; ++index) {
        std::string name = VisualizerInputName(index);
        if (FindPort(visualizer, name) == nullptr) {
            return name;
        }
    }
}

ConnectCheck CanConnect(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from, const cosim::PortRef& to) {
    const ssp::SsdComponent* producer = FindComponent(document, from.node);
    const ssp::SsdComponent* consumer = FindComponent(document, to.node);
    if (producer == nullptr || consumer == nullptr) {
        return Refused("The component " + Quoted(producer == nullptr ? from.node : to.node) + " does not exist.");
    }
    if (from.node == to.node) {
        return Refused("A component cannot be connected to itself.");
    }
    const ssp::SsdPort* output = FindPort(*producer, from.port);
    if (output == nullptr || output->direction != ssp::PortDirection::kOutput) {
        return Refused(PortText(from) + (output == nullptr ? " does not exist." : " is an input; a connection starts at an output."));
    }
    ConnectCheck check;
    check.adds_visualizer_input = consumer->kind == cosim::NodeKind::kVisualizer && to.port == FreeVisualizerInput(*consumer) && FindPort(*consumer, to.port) == nullptr;
    const ssp::SsdPort* input = FindPort(*consumer, to.port);
    if (!check.adds_visualizer_input && (input == nullptr || input->direction != ssp::PortDirection::kInput)) {
        return Refused(PortText(to) + (input == nullptr ? " does not exist." : " is an output; a connection ends at an input."));
    }
    for (std::size_t index = 0; index < document.connections.size(); ++index) {
        const ssp::SsdConnection& connection = document.connections[index];
        const bool same_output = connection.from.node == from.node && connection.from.port == from.port;
        if (same_output && connection.to.node == to.node && connection.to.port == to.port) {
            return Refused(PortText(from) + " is already connected to " + PortText(to) + ".");
        }
        if (same_output && consumer->kind == cosim::NodeKind::kVisualizer && connection.to.node == to.node) {
            return Refused(PortText(from) + " is already shown by the visualizer at " + connection.to.port + ".");
        }
        if (connection.to.node == to.node && connection.to.port == to.port) {
            check.replaces = index;
        }
    }
    std::string problem = TypeProblem(document, interfaces, from, to);
    if (!problem.empty()) {
        return Refused(std::move(problem));
    }
    check.allowed = true;
    return check;
}

std::vector<ssp::ValidationIssue> CheckSystem(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const std::string& source) {
    return SystemChecker(document, interfaces, source).Run();
}

}  // namespace vecosim::editor
