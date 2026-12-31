// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_edits.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <utility>

#include "cosim/rational.h"
#include "editor/built_in_interfaces.h"
#include "editor/system_checks.h"
#include "ssp/ssd_system.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {

namespace {

constexpr char kFirstPrintable = 0x20;
constexpr std::string_view kDefaultBase = "Component";
constexpr std::string_view kVisualizerBase = "Visualizer";
constexpr std::string_view kTraceWriterBase = "TraceWriter";
constexpr std::string_view kTracePlayerBase = "TracePlayer";
constexpr std::string_view kRecordPrefix = "Record_";

std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

bool HasControlCharacter(const std::string& text) {
    return std::any_of(text.begin(), text.end(), [](const char character) { return character >= 0 && character < kFirstPrintable; });
}

ssp::SsdComponent& FindOrThrow(ssp::SsdDocument& document, const std::string& name) {
    const auto found = std::find_if(document.components.begin(), document.components.end(), [&name](const ssp::SsdComponent& component) { return component.name == name; });
    if (found == document.components.end()) {
        throw EditError("The component " + Quoted(name) + " does not exist.", "Choose a component of the system.");
    }
    return *found;
}

const ssp::SsdComponent& FindOrThrow(const ssp::SsdDocument& document, const std::string& name) {
    const ssp::SsdComponent* component = FindComponent(document, name);
    if (component == nullptr) {
        throw EditError("The component " + Quoted(name) + " does not exist.", "Choose a component of the system.");
    }
    return *component;
}

std::optional<ssp::PortDirection> DirectionOf(const fmi::OsmpPortKind kind) {
    switch (kind) {
        case fmi::OsmpPortKind::kInput:
            return ssp::PortDirection::kInput;
        case fmi::OsmpPortKind::kOutput:
            return ssp::PortDirection::kOutput;
        case fmi::OsmpPortKind::kConfigRequest:
        case fmi::OsmpPortKind::kConfig:
        case fmi::OsmpPortKind::kGroundTruthInit:
            break;
    }
    return std::nullopt;
}

// The OSMP inputs and outputs of an interface as SSD ports, in interface order, each name once.
std::vector<ssp::SsdPort> InterfacePorts(const fmi::FmuInterface& fmu_interface) {
    std::vector<ssp::SsdPort> ports;
    std::set<std::string> names;
    for (const fmi::OsmpPort& port : fmu_interface.ports) {
        const std::optional<ssp::PortDirection> direction = DirectionOf(port.kind);
        if (direction && names.insert(port.name).second) {
            ports.push_back(ssp::SsdPort {port.name, *direction, {}});
        }
    }
    return ports;
}

// Whether a port of the SSD is still a port of the FMU (CompareInterface()).
bool IsKept(const ssp::SsdPort& port, const fmi::FmuInterface& fmu_interface) {
    return std::any_of(fmu_interface.ports.begin(), fmu_interface.ports.end(), [&port](const fmi::OsmpPort& candidate) {
        if (candidate.name != port.name) {
            return false;
        }
        const std::optional<ssp::PortDirection> direction = DirectionOf(candidate.kind);
        return direction ? *direction == port.direction : ssp::IsConfigurationPort(port.name);
    });
}

bool Touches(const ssp::SsdConnection& connection, const std::string& component, const std::string& port) {
    return (connection.from.node == component && connection.from.port == port) || (connection.to.node == component && connection.to.port == port);
}

// Visualizer inputs grow and shrink with their connections: inputs without connection are
// removed, the others renumbered in their order, and the ground-truth input follows its input.
void NormalizeVisualizers(ssp::SsdDocument& document) {
    for (ssp::SsdComponent& visualizer : document.components) {
        if (visualizer.kind != cosim::NodeKind::kVisualizer) {
            continue;
        }
        std::vector<ssp::SsdPort> kept;
        std::map<std::string, std::string> renamed;
        for (ssp::SsdPort& port : visualizer.ports) {
            const bool connected = std::any_of(document.connections.begin(), document.connections.end(),
                                               [&](const ssp::SsdConnection& connection) { return connection.to.node == visualizer.name && connection.to.port == port.name; });
            if (!connected) {
                continue;
            }
            std::string name = VisualizerInputName(kept.size());
            renamed[port.name] = name;
            port.name = std::move(name);
            kept.push_back(std::move(port));
        }
        visualizer.ports = std::move(kept);
        for (ssp::SsdConnection& connection : document.connections) {
            if (connection.to.node == visualizer.name) {
                // A connection into a port the visualizer does not declare is an Error of ValidateDocument(); it stays.
                const auto found = renamed.find(connection.to.port);
                if (found != renamed.end()) {
                    connection.to.port = found->second;
                }
            }
        }
        if (visualizer.ground_truth_input) {
            const auto found = renamed.find(*visualizer.ground_truth_input);
            visualizer.ground_truth_input = found == renamed.end() ? std::nullopt : std::optional<std::string>(found->second);
        }
    }
}

// The drawn size stored in a geometry, for a node moved without a known size; else kDefaultNodeSize.
CanvasSize StoredSize(const std::optional<ssp::SsdGeometry>& geometry) {
    if (!geometry) {
        return kDefaultNodeSize;
    }
    const auto x1 = ssp::ParseReal(geometry->x1);
    const auto y1 = ssp::ParseReal(geometry->y1);
    const auto x2 = ssp::ParseReal(geometry->x2);
    const auto y2 = ssp::ParseReal(geometry->y2);
    if (!x1 || !y1 || !x2 || !y2) {
        return kDefaultNodeSize;
    }
    return CanvasSize {std::abs(*x2 - *x1), std::abs(*y2 - *y1)};
}

ssp::SsdDocument AddComponent(const ssp::SsdDocument& document, ssp::SsdComponent component, const CanvasPoint& position, const CanvasSize& size) {
    component.geometry = SspGeometry(position, size);
    ssp::SsdDocument edited = document;
    edited.components.push_back(std::move(component));
    return edited;
}

ssp::SsdComponent TraceWriter(const ssp::SsdDocument& document, const std::string_view base, const std::string& output_folder) {
    ssp::SsdComponent writer;
    writer.name = UniqueComponentName(document, base);
    writer.kind = cosim::NodeKind::kTraceWriter;
    writer.ports.push_back(ssp::SsdPort {std::string(ssp::kTraceWriterInput), ssp::PortDirection::kInput, {}});
    if (!output_folder.empty()) {
        writer.parameters.push_back(ssp::SsdParameter {std::string(ssp::kTraceWriterOutputFolder), ssp::ParameterType::kString, output_folder, true, {}});
    }
    return writer;
}

bool IsValidValue(const ssp::ParameterType type, const std::string& value) {
    switch (type) {
        case ssp::ParameterType::kReal:
            return ssp::ParseReal(value).has_value();
        case ssp::ParameterType::kInteger:
            return ssp::ParseInteger(value).has_value();
        case ssp::ParameterType::kBoolean:
            return ssp::ParseBoolean(value).has_value();
        case ssp::ParameterType::kString:
            break;
    }
    return true;
}

std::optional<cosim::Rational> ParseTime(const std::optional<std::string>& text, const std::string& what) {
    if (!text) {
        return std::nullopt;
    }
    std::optional<cosim::Rational> time = cosim::Rational::Parse(*text);
    if (!time) {
        throw EditError("The " + what + " " + Quoted(*text) + " is not a number.", "Write the time in seconds, e.g. 10 or 0.5.");
    }
    return time;
}

}  // namespace

EditError::EditError(const std::string& message, std::string hint) : std::runtime_error(message), hint_(std::move(hint)) {}

std::optional<std::string> NameProblem(const ssp::SsdDocument& document, const std::string& name, const std::string& current) {
    if (name.empty()) {
        return "A component needs a name.";
    }
    if (name.find('.') != std::string::npos) {
        return "A component name cannot contain a dot.";
    }
    if (HasControlCharacter(name)) {
        return "A component name cannot contain control characters.";
    }
    if (name != current && FindComponent(document, name) != nullptr) {
        return "The name " + Quoted(name) + " is used by another component.";
    }
    return std::nullopt;
}

std::string UniqueComponentName(const ssp::SsdDocument& document, const std::string_view base) {
    std::string name(base.empty() ? kDefaultBase : base);
    std::replace_if(name.begin(), name.end(), [](const char character) { return character == '.' || (character >= 0 && character < kFirstPrintable); }, '_');
    if (FindComponent(document, name) == nullptr) {
        return name;
    }
    for (std::size_t number = 2;; ++number) {
        std::string candidate = name + "_" + std::to_string(number);
        if (FindComponent(document, candidate) == nullptr) {
            return candidate;
        }
    }
}

ssp::SsdDocument AddFmu(const ssp::SsdDocument& document, const std::string& fmu, const fmi::FmuInterface& fmu_interface, const CanvasPoint& position, const CanvasSize& size) {
    std::string base = fmu_interface.model_identifier.empty() ? fmu_interface.model_name : fmu_interface.model_identifier;
    if (base.empty()) {
        base = std::filesystem::u8path(fmu).stem().u8string();
    }
    ssp::SsdComponent component;
    component.name = UniqueComponentName(document, base);
    component.kind = cosim::NodeKind::kFmu;
    component.source = fmu;
    component.ports = InterfacePorts(fmu_interface);
    return AddComponent(document, std::move(component), position, size);
}

ssp::SsdDocument AddBuiltIn(const ssp::SsdDocument& document, const cosim::NodeKind kind, const CanvasPoint& position, const CanvasSize& size, const std::string& output_folder) {
    if (kind == cosim::NodeKind::kTraceWriter) {
        return AddComponent(document, TraceWriter(document, kTraceWriterBase, output_folder), position, size);
    }
    if (kind == cosim::NodeKind::kTracePlayer) {
        ssp::SsdComponent player;
        player.name = UniqueComponentName(document, kTracePlayerBase);
        player.kind = cosim::NodeKind::kTracePlayer;
        player.ports.push_back(ssp::SsdPort {std::string(ssp::kTracePlayerOutput), ssp::PortDirection::kOutput, {}});
        return AddComponent(document, std::move(player), position, size);
    }
    if (kind != cosim::NodeKind::kVisualizer) {
        throw EditError("An FMU is not a built-in node.", "Add the FMU from its file.");
    }
    if (std::any_of(document.components.begin(), document.components.end(), [](const ssp::SsdComponent& component) { return component.kind == cosim::NodeKind::kVisualizer; })) {
        throw EditError("The system already has a visualizer.", "Connect further streams to the existing visualizer; one visualizer shows any number of streams.");
    }
    ssp::SsdComponent visualizer;
    visualizer.name = UniqueComponentName(document, kVisualizerBase);
    visualizer.kind = cosim::NodeKind::kVisualizer;
    return AddComponent(document, std::move(visualizer), position, size);
}

ssp::SsdDocument Remove(const ssp::SsdDocument& document, const std::vector<std::string>& components, const std::vector<std::size_t>& connections) {
    for (const std::string& name : components) {
        FindOrThrow(document, name);
    }
    for (const std::size_t index : connections) {
        if (index >= document.connections.size()) {
            throw EditError("The connection " + std::to_string(index + 1) + " does not exist.", "Choose a connection of the system.");
        }
    }
    const std::set<std::string> removed(components.begin(), components.end());
    const std::set<std::size_t> removed_connections(connections.begin(), connections.end());
    ssp::SsdDocument edited = document;
    edited.components.erase(std::remove_if(edited.components.begin(), edited.components.end(), [&removed](const ssp::SsdComponent& item) { return removed.count(item.name) != 0; }),
                            edited.components.end());
    edited.connections.clear();
    for (std::size_t index = 0; index < document.connections.size(); ++index) {
        const ssp::SsdConnection& connection = document.connections[index];
        if (removed_connections.count(index) == 0 && removed.count(connection.from.node) == 0 && removed.count(connection.to.node) == 0) {
            edited.connections.push_back(connection);
        }
    }
    auto& ignored = edited.ignored_connections;
    ignored.erase(std::remove_if(ignored.begin(), ignored.end(),
                                 [&removed](const ssp::SsdIgnoredConnection& item) { return removed.count(item.start_element) != 0 || removed.count(item.end_element) != 0; }),
                  ignored.end());
    NormalizeVisualizers(edited);
    return edited;
}

ssp::SsdDocument Rename(const ssp::SsdDocument& document, const std::string& from, const std::string& to) {
    FindOrThrow(document, from);
    if (const std::optional<std::string> problem = NameProblem(document, to, from)) {
        throw EditError(*problem, "Give every component a unique name without dots.");
    }
    ssp::SsdDocument edited = document;
    FindOrThrow(edited, from).name = to;
    for (ssp::SsdConnection& connection : edited.connections) {
        for (cosim::PortRef* end : {&connection.from, &connection.to}) {
            if (end->node == from) {
                end->node = to;
            }
        }
    }
    for (ssp::SsdIgnoredConnection& connection : edited.ignored_connections) {
        for (std::string* element : {&connection.start_element, &connection.end_element}) {
            if (*element == from) {
                *element = to;
            }
        }
    }
    return edited;
}

ssp::SsdDocument SetSystemName(const ssp::SsdDocument& document, const std::string& name) {
    if (name.empty() || HasControlCharacter(name)) {
        throw EditError("The system name must not be empty or contain control characters.", "Enter a name for the system.");
    }
    ssp::SsdDocument edited = document;
    edited.name = name;
    return edited;
}

ssp::SsdDocument Move(const ssp::SsdDocument& document, const std::map<std::string, CanvasPoint>& positions, const std::map<std::string, CanvasSize>& sizes) {
    ssp::SsdDocument edited = document;
    for (const auto& [name, position] : positions) {
        ssp::SsdComponent& component = FindOrThrow(edited, name);
        if (component.geometry && CanvasPosition(*component.geometry) == position) {
            continue;
        }
        const auto size = sizes.find(name);
        ssp::SsdGeometry geometry = SspGeometry(position, size == sizes.end() ? StoredSize(component.geometry) : size->second);
        if (component.geometry) {
            geometry.attributes = component.geometry->attributes;
        }
        component.geometry = std::move(geometry);
    }
    return edited;
}

ssp::SsdDocument Connect(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from, const cosim::PortRef& to) {
    const ConnectCheck check = CanConnect(document, interfaces, from, to);
    if (!check.allowed) {
        throw EditError(check.reason, "Connect an output to an input that accepts its message type.");
    }
    ssp::SsdDocument edited = document;
    if (check.adds_visualizer_input) {
        FindOrThrow(edited, to.node).ports.push_back(ssp::SsdPort {to.port, ssp::PortDirection::kInput, {}});
    }
    if (check.replaces) {
        edited.connections.at(*check.replaces) = ssp::SsdConnection(from, to);
    } else {
        edited.connections.emplace_back(from, to);
    }
    NormalizeVisualizers(edited);
    return edited;
}

ssp::SsdDocument ConnectToVisualizer(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from) {
    const auto visualizer =
        std::find_if(document.components.begin(), document.components.end(), [](const ssp::SsdComponent& component) { return component.kind == cosim::NodeKind::kVisualizer; });
    if (visualizer == document.components.end()) {
        throw EditError("The system has no visualizer.", "Add a visualizer from the library first.");
    }
    return Connect(document, interfaces, from, cosim::PortRef {visualizer->name, FreeVisualizerInput(*visualizer)});
}

ssp::SsdDocument Disconnect(const ssp::SsdDocument& document, const std::size_t connection) { return Remove(document, {}, {connection}); }

ssp::SsdDocument SetParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name, const ssp::ParameterType type, const std::string& value) {
    if (!IsValidValue(type, value)) {
        throw EditError("The value " + Quoted(value) + " of " + Quoted(name) + " does not fit the parameter's type.",
                        type == ssp::ParameterType::kBoolean ? "Write true or false." : "Write a number; Integer values have no decimals.");
    }
    if (name.empty() || HasControlCharacter(name)) {
        throw EditError("A parameter needs a name without control characters.", "Enter the name of one of the FMU's parameters.");
    }
    if (HasControlCharacter(value)) {
        throw EditError("The value of " + Quoted(name) + " contains a control character, which cannot be saved.", "Remove the control character.");
    }
    ssp::SsdDocument edited = document;
    ssp::SsdComponent& target = FindOrThrow(edited, component);
    const auto found = std::find_if(target.parameters.begin(), target.parameters.end(), [&name](const ssp::SsdParameter& parameter) { return parameter.name == name; });
    if (found == target.parameters.end()) {
        target.parameters.push_back(ssp::SsdParameter {name, type, value, false, {}});
    } else {
        found->type = type;
        found->value = value;
        found->is_path = found->is_path && type == ssp::ParameterType::kString;
    }
    return edited;
}

ssp::SsdDocument ResetParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name) {
    ssp::SsdDocument edited = document;
    auto& parameters = FindOrThrow(edited, component).parameters;
    parameters.erase(std::remove_if(parameters.begin(), parameters.end(), [&name](const ssp::SsdParameter& parameter) { return parameter.name == name; }), parameters.end());
    return edited;
}

ssp::SsdDocument SetPathParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name, const bool is_path) {
    ssp::SsdDocument edited = document;
    auto& parameters = FindOrThrow(edited, component).parameters;
    const auto found = std::find_if(parameters.begin(), parameters.end(), [&name](const ssp::SsdParameter& parameter) { return parameter.name == name; });
    if (found == parameters.end() || found->type != ssp::ParameterType::kString) {
        throw EditError("Only a String parameter with a value can be a path; " + Quoted(name) + " is none.", "Set a String value for the parameter first.");
    }
    found->is_path = is_path;
    return edited;
}

ssp::SsdDocument SetStepSize(const ssp::SsdDocument& document, const std::string& component, const std::string& text) {
    ssp::SsdDocument edited = document;
    ssp::SsdComponent& target = FindOrThrow(edited, component);
    if (target.kind != cosim::NodeKind::kFmu && target.kind != cosim::NodeKind::kTracePlayer) {
        throw EditError("Trace writers and the visualizer have no step size; they run when their input changes.", "Set the step size of the node that produces the stream.");
    }
    std::optional<std::string> step_size;
    // OpenMCx reads a decimal; a fraction such as "1/30" is written as its closest decimal there.
    std::optional<std::string> open_mcx_step;
    if (!text.empty()) {
        const std::optional<cosim::Rational> step = cosim::Rational::Parse(text);
        if (!step || *step <= cosim::Rational()) {
            throw EditError("The step size " + Quoted(text) + " is not a positive number.",
                            R"(Write seconds as a decimal or a fraction, e.g. "0.05" or "1/30", or leave it empty.)");
        }
        step_size = text;
        open_mcx_step = ssp::ParseReal(text) ? text : ssp::FormatDecimal(*step);
    }
    target.step_size = step_size;
    ssp::SetOpenMcxStepSize(target, open_mcx_step);
    return edited;
}

ssp::SsdDocument SetGroundTruthInput(const ssp::SsdDocument& document, const std::string& visualizer, const std::optional<std::string>& input) {
    ssp::SsdDocument edited = document;
    ssp::SsdComponent& target = FindOrThrow(edited, visualizer);
    if (target.kind != cosim::NodeKind::kVisualizer) {
        throw EditError(Quoted(visualizer) + " is not a visualizer.", "Choose the ground-truth input on the visualizer.");
    }
    if (input && std::none_of(target.ports.begin(), target.ports.end(), [&input](const ssp::SsdPort& port) { return port.name == *input; })) {
        throw EditError("The visualizer has no input " + Quoted(*input) + ".", "Choose one of its connected inputs.");
    }
    target.ground_truth_input = input;
    return edited;
}

ssp::SsdDocument SetExcludedFromParallelExecution(const ssp::SsdDocument& document, const std::string& component, const bool excluded) {
    ssp::SsdDocument edited = document;
    ssp::SsdComponent& target = FindOrThrow(edited, component);
    if (target.kind != cosim::NodeKind::kFmu) {
        throw EditError(Quoted(component) + " is not an FMU.", "Only FMUs can be excluded from the parallel execution.");
    }
    target.exclude_from_parallel = excluded;
    return edited;
}

ssp::SsdDocument SetExperiment(const ssp::SsdDocument& document, const ssp::SsdExperiment& settings) {
    const std::optional<cosim::Rational> start = ParseTime(settings.start_time, "start time");
    const std::optional<cosim::Rational> stop = ParseTime(settings.stop_time, "stop time");
    if (stop && *stop <= start.value_or(cosim::Rational())) {
        throw EditError("The stop time must be after the start time.", "Set a later stop time, or leave it empty to run until stopped.");
    }
    ssp::SsdDocument edited = document;
    ssp::SsdExperiment& experiment = edited.experiment;
    experiment.start_time = settings.start_time;
    experiment.stop_time = settings.stop_time;
    experiment.end_type = settings.end_type;
    experiment.pacing = settings.pacing;
    experiment.execution = settings.execution;
    // OpenMCx's end type follows the effective one, so that reading the file again (where OpenMCx's end type applies
    // without Vecosim's) gives the same end type.
    ssp::SetOpenMcxEndType(experiment, settings.end_type.value_or(cosim::EndType::kFirstComponent));
    return edited;
}

ssp::SsdDocument RecordOutput(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& output, const CanvasPoint& position, const CanvasSize& size,
                              const std::string& output_folder) {
    FindOrThrow(document, output.node);
    ssp::SsdDocument edited = AddComponent(document, TraceWriter(document, std::string(kRecordPrefix) + output.node, output_folder), position, size);
    const std::string writer = edited.components.back().name;
    return Connect(edited, interfaces, output, cosim::PortRef {writer, std::string(ssp::kTraceWriterInput)});
}

ssp::SsdDocument RecordVisualizedStreams(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const std::string& visualizer, const CanvasPoint& position,
                                         const CanvasSize& size, const std::string& output_folder) {
    if (FindOrThrow(document, visualizer).kind != cosim::NodeKind::kVisualizer) {
        throw EditError(Quoted(visualizer) + " is not a visualizer.", "Record the streams the visualizer shows from the visualizer's menu.");
    }
    const auto recorded = [](const ssp::SsdDocument& system, const cosim::PortRef& output) {
        return std::any_of(system.connections.begin(), system.connections.end(), [&](const ssp::SsdConnection& connection) {
            const ssp::SsdComponent* consumer = FindComponent(system, connection.to.node);
            return connection.from.node == output.node && connection.from.port == output.port && consumer != nullptr && consumer->kind == cosim::NodeKind::kTraceWriter;
        });
    };
    ssp::SsdDocument edited = document;
    CanvasPoint next = position;
    for (const ssp::SsdConnection& connection : document.connections) {
        if (connection.to.node != visualizer || recorded(edited, connection.from)) {
            continue;
        }
        edited = RecordOutput(edited, interfaces, connection.from, next, size, output_folder);
        next.y += size.height + kLayoutRowGap;
    }
    return edited;
}

ssp::SsdDocument SetOutputFolder(const ssp::SsdDocument& document, const std::string& writer, const std::string& folder) {
    if (FindOrThrow(document, writer).kind != cosim::NodeKind::kTraceWriter) {
        throw EditError(Quoted(writer) + " is not a trace writer.", "Set the output folder of a trace writer.");
    }
    const std::string name(ssp::kTraceWriterOutputFolder);
    if (folder.empty()) {
        return ResetParameter(document, writer, name);
    }
    return SetPathParameter(SetParameter(document, writer, name, ssp::ParameterType::kString, folder), writer, name, true);
}

ssp::SsdDocument SetTraceFormat(const ssp::SsdDocument& document, const std::string& writer, const osi::TraceFileFormat format) {
    if (FindOrThrow(document, writer).kind != cosim::NodeKind::kTraceWriter) {
        throw EditError(Quoted(writer) + " is not a trace writer.", "Set the file format of a trace writer.");
    }
    const std::string name(ssp::kTraceWriterFormat);
    // The binary format is the default; leaving the parameter out keeps systems from before the option unchanged.
    if (format == osi::TraceFileFormat::kBinary) {
        return ResetParameter(document, writer, name);
    }
    return SetParameter(document, writer, name, ssp::ParameterType::kString, std::string(osi::ToString(format)));
}

ssp::SsdDocument SetTraceFile(const ssp::SsdDocument& document, const std::string& player, const std::string& file) {
    if (FindOrThrow(document, player).kind != cosim::NodeKind::kTracePlayer) {
        throw EditError(Quoted(player) + " is not a trace player.", "Set the trace file of a trace player.");
    }
    const std::string name(ssp::kTracePlayerTraceFile);
    if (file.empty()) {
        return ResetParameter(document, player, name);
    }
    return SetPathParameter(SetParameter(document, player, name, ssp::ParameterType::kString, file), player, name, true);
}

ssp::SsdDocument SetTraceChannel(const ssp::SsdDocument& document, const std::string& player, const std::string& channel) {
    if (FindOrThrow(document, player).kind != cosim::NodeKind::kTracePlayer) {
        throw EditError(Quoted(player) + " is not a trace player.", "Set the channel of a trace player.");
    }
    const std::string name(ssp::kTracePlayerChannel);
    if (channel.empty()) {
        return ResetParameter(document, player, name);
    }
    return SetParameter(document, player, name, ssp::ParameterType::kString, channel);
}

std::string DefaultOutputFolder(const std::filesystem::path& ssd) { return (ssd.parent_path() / "output").generic_u8string(); }

ssp::SsdDocument FillMissingOutputFolders(const ssp::SsdDocument& document, const std::string& folder) {
    if (folder.empty()) {
        return document;
    }
    ssp::SsdDocument edited = document;
    for (const ssp::SsdComponent& component : document.components) {
        if (component.kind != cosim::NodeKind::kTraceWriter) {
            continue;
        }
        const auto& parameters = component.parameters;
        const bool has_folder = std::any_of(parameters.begin(), parameters.end(),
                                            [](const ssp::SsdParameter& parameter) { return parameter.name == ssp::kTraceWriterOutputFolder && !parameter.value.empty(); });
        if (!has_folder) {
            edited = SetOutputFolder(edited, component.name, folder);
        }
    }
    return edited;
}

ssp::SsdDocument SetFmuSource(const ssp::SsdDocument& document, const std::string& component, const std::string& fmu) {
    if (FindOrThrow(document, component).kind != cosim::NodeKind::kFmu) {
        throw EditError("Built-in nodes have no FMU file.", "Locate the FMU of an FMU component.");
    }
    if (fmu.empty() || HasControlCharacter(fmu)) {
        throw EditError("The FMU path is empty or contains control characters.", "Choose an .fmu file.");
    }
    ssp::SsdDocument edited = document;
    FindOrThrow(edited, component).source = fmu;
    return edited;
}

InterfaceDiff CompareInterface(const ssp::SsdDocument& document, const std::string& component, const fmi::FmuInterface& fmu_interface) {
    const ssp::SsdComponent& target = FindOrThrow(document, component);
    InterfaceDiff diff;
    for (const ssp::SsdPort& port : target.ports) {
        if (!IsKept(port, fmu_interface)) {
            diff.removed.push_back(port.name);
        }
    }
    for (ssp::SsdPort& port : InterfacePorts(fmu_interface)) {
        const bool present = std::any_of(target.ports.begin(), target.ports.end(),
                                         [&port](const ssp::SsdPort& existing) { return existing.name == port.name && existing.direction == port.direction; });
        if (!present) {
            diff.added.push_back(std::move(port));
        }
    }
    for (std::size_t index = 0; index < document.connections.size(); ++index) {
        const ssp::SsdConnection& connection = document.connections[index];
        if (std::any_of(diff.removed.begin(), diff.removed.end(), [&](const std::string& port) { return Touches(connection, component, port); })) {
            diff.dropped_connections.push_back(index);
        }
    }
    return diff;
}

ssp::SsdDocument ReloadInterface(const ssp::SsdDocument& document, const std::string& component, const fmi::FmuInterface& fmu_interface) {
    if (FindOrThrow(document, component).kind != cosim::NodeKind::kFmu) {
        throw EditError("Built-in nodes have no FMU to update from.", "Update an FMU component.");
    }
    InterfaceDiff diff = CompareInterface(document, component, fmu_interface);
    ssp::SsdDocument edited = Remove(document, {}, diff.dropped_connections);
    ssp::SsdComponent& target = FindOrThrow(edited, component);
    auto& ports = target.ports;
    ports.erase(std::remove_if(ports.begin(), ports.end(), [&fmu_interface](const ssp::SsdPort& port) { return !IsKept(port, fmu_interface); }), ports.end());
    for (ssp::SsdPort& port : diff.added) {
        ports.push_back(std::move(port));
    }
    auto& ignored = edited.ignored_connections;
    ignored.erase(std::remove_if(ignored.begin(), ignored.end(),
                                 [&](const ssp::SsdIgnoredConnection& connection) {
                                     return std::any_of(diff.removed.begin(), diff.removed.end(), [&](const std::string& port) {
                                         return (connection.start_element == component && connection.start_connector.rfind(port + ".", 0) == 0) ||
                                                (connection.end_element == component && connection.end_connector.rfind(port + ".", 0) == 0);
                                     });
                                 }),
                  ignored.end());
    return edited;
}

}  // namespace vecosim::editor
