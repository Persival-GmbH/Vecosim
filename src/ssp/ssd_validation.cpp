// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_validation.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

#include "cosim/rational.h"

namespace vecosim::ssp {

namespace {

constexpr std::string_view kVisualizerInputPrefix = "OSMPIn[";

std::string Quoted(const std::string_view text) { return "\"" + std::string(text) + "\""; }

std::string_view WithoutPlus(std::string_view text) {
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
    }
    return text;
}

// "OSMPIn[n]" with n >= 1, as the visualizer's inputs are named: one per stream.
bool IsVisualizerInput(const std::string_view name) {
    if (name.size() <= kVisualizerInputPrefix.size() + 1 || name.substr(0, kVisualizerInputPrefix.size()) != kVisualizerInputPrefix || name.back() != ']') {
        return false;
    }
    const std::string_view index = name.substr(kVisualizerInputPrefix.size(), name.size() - kVisualizerInputPrefix.size() - 1);
    unsigned int value = 0;
    const auto [end, error] = std::from_chars(index.data(), index.data() + index.size(), value);
    return error == std::errc() && end == index.data() + index.size() && value >= 1 && index.front() != '0';
}

const char* ParameterTypeName(const ParameterType type) {
    switch (type) {
        case ParameterType::kReal:
            return "Real";
        case ParameterType::kInteger:
            return "Integer";
        case ParameterType::kBoolean:
            return "Boolean";
        case ParameterType::kString:
            break;
    }
    return "String";
}

bool IsValidValue(const SsdParameter& parameter) {
    switch (parameter.type) {
        case ParameterType::kReal:
            return ParseReal(parameter.value).has_value();
        case ParameterType::kInteger:
            return ParseInteger(parameter.value).has_value();
        case ParameterType::kBoolean:
            return ParseBoolean(parameter.value).has_value();
        case ParameterType::kString:
            break;
    }
    return true;
}

/// The part of the document a problem concerns.
struct Subject {
    std::string component;
    std::string port;
    std::string parameter;
    std::optional<std::size_t> connection;
};

/// Collects the problems of one document.
class Validator {
   public:
    Validator(const SsdDocument& document, std::string source) : document_(&document), source_(std::move(source)) {
        for (const SsdComponent& component : document.components) {
            components_.emplace(component.name, &component);
        }
    }

    std::vector<ValidationIssue> Run() {
        CheckExperiment();
        std::set<std::string> names;
        std::size_t visualizers = 0;
        for (const SsdComponent& component : document_->components) {
            if (component.name.empty()) {
                Error({}, "A component has no name.", "Give every component a unique name.");
            } else if (!names.insert(component.name).second) {
                Error({component.name}, "The component name " + Quoted(component.name) + " is used more than once.", "Give every component a unique name.");
            }
            if (component.kind == cosim::NodeKind::kVisualizer && ++visualizers == 2) {
                Error({component.name}, "The system has more than one visualizer.", "Remove all visualizers but one; one visualizer shows any number of streams.");
            }
            CheckComponent(component);
        }
        CheckConnections();
        return std::move(issues_);
    }

   private:
    void Add(const report::Severity severity, Subject subject, std::string message, std::string hint) {
        issues_.push_back(ValidationIssue {report::Report {severity, source_, std::move(message), std::move(hint)}, std::move(subject.component), std::move(subject.port),
                                           std::move(subject.parameter), subject.connection});
    }

    void Error(Subject subject, std::string message, std::string hint) { Add(report::Severity::kError, std::move(subject), std::move(message), std::move(hint)); }

    void Warning(Subject subject, std::string message, std::string hint) { Add(report::Severity::kWarning, std::move(subject), std::move(message), std::move(hint)); }

    void CheckExperiment() {
        const SsdExperiment& experiment = document_->experiment;
        std::optional<cosim::Rational> start;
        std::optional<cosim::Rational> stop;
        if (experiment.start_time) {
            start = cosim::Rational::Parse(*experiment.start_time);
            if (!start) {
                Error({}, "The start time " + Quoted(*experiment.start_time) + " is not a number.", "Write the start time in seconds, e.g. startTime=\"0\".");
            }
        }
        if (experiment.stop_time) {
            stop = cosim::Rational::Parse(*experiment.stop_time);
            if (!stop) {
                Error({}, "The stop time " + Quoted(*experiment.stop_time) + " is not a number.", "Write the stop time in seconds, e.g. stopTime=\"10\".");
            }
        }
        if (stop.has_value() && stop.value() <= start.value_or(cosim::Rational())) {
            Error({}, "The stop time " + Quoted(experiment.stop_time.value_or("")) + " is not after the start time.",
                  "Set a stop time after the start time, or remove it to run until stopped.");
        }
    }

    void CheckComponent(const SsdComponent& component) {
        const std::string name = Quoted(component.name);
        if (component.kind == cosim::NodeKind::kFmu && component.source.empty()) {
            Error({component.name}, "The FMU component " + name + " has no FMU file.", "Set the component's source to the FMU file, relative to the system file.");
        }
        if (component.step_size) {
            const std::optional<cosim::Rational> step = cosim::Rational::Parse(*component.step_size);
            if (!step || *step <= cosim::Rational()) {
                Error({component.name}, "The step size " + Quoted(*component.step_size) + " of " + name + " is not a positive number.",
                      R"(Write the step size in seconds as a decimal or a fraction, e.g. "0.05" or "1/30".)");
            }
        }
        if (component.geometry) {
            const SsdGeometry& geometry = *component.geometry;
            for (const std::string* value : {&geometry.x1, &geometry.y1, &geometry.x2, &geometry.y2}) {
                if (!ParseReal(*value)) {
                    Error({component.name}, "The position of " + name + " contains " + Quoted(*value) + ", which is not a number.",
                          "Correct or remove the component's ElementGeometry.");
                    break;
                }
            }
        }
        CheckPorts(component);
        CheckParameters(component);
    }

    void CheckPorts(const SsdComponent& component) {
        const std::string name = Quoted(component.name);
        std::set<std::string> port_names;
        for (const SsdPort& port : component.ports) {
            if (!port_names.insert(port.name).second) {
                Error({component.name, port.name}, "The port " + Quoted(port.name) + " of " + name + " is declared more than once.", "Declare each port of a component once.");
            }
            if (component.kind == cosim::NodeKind::kTraceWriter && (port.name != kTraceWriterInput || port.direction != PortDirection::kInput)) {
                Error({component.name, port.name}, "The trace writer " + name + " has the port " + Quoted(port.name) + "; a trace writer only has the input \"OSMPIn\".",
                      "Remove the port; use one trace writer per recorded stream.");
            }
            if (component.kind == cosim::NodeKind::kTracePlayer && (port.name != kTracePlayerOutput || port.direction != PortDirection::kOutput)) {
                Error({component.name, port.name}, "The trace player " + name + " has the port " + Quoted(port.name) + "; a trace player only has the output \"OSMPOut\".",
                      "Remove the port; use one trace player per played stream.");
            }
            if (component.kind == cosim::NodeKind::kVisualizer && (!IsVisualizerInput(port.name) || port.direction != PortDirection::kInput)) {
                Error({component.name, port.name},
                      "The visualizer " + name + " has the port " + Quoted(port.name) + R"(; a visualizer only has inputs "OSMPIn[1]", "OSMPIn[2]" and so on.)",
                      "Remove the port or rename it to the next free OSMPIn[n].");
            }
        }
        if (component.kind == cosim::NodeKind::kTracePlayer && port_names.count(std::string(kTracePlayerOutput)) == 0) {
            Warning({component.name}, "The trace player " + name + " has no output \"OSMPOut\" and plays to nobody.", "Connect the trace player to an input, or remove it.");
        }
        if (component.kind == cosim::NodeKind::kTraceWriter && port_names.count(std::string(kTraceWriterInput)) == 0) {
            Warning({component.name}, "The trace writer " + name + " has no input \"OSMPIn\" and records nothing.", "Connect an output to the trace writer, or remove it.");
        }
        CheckGroundTruthInput(component);
    }

    // the ground-truth source names an input of the visualizer.
    void CheckGroundTruthInput(const SsdComponent& component) {
        if (!component.ground_truth_input) {
            return;
        }
        const std::string name = Quoted(component.name);
        const std::string& input = *component.ground_truth_input;
        if (component.kind != cosim::NodeKind::kVisualizer) {
            Error({component.name}, "The component " + name + " has a ground-truth input, but only a visualizer has one.",
                  "Remove the attribute groundTruthInput from the component's annotation.");
            return;
        }
        const bool declared =
            std::any_of(component.ports.begin(), component.ports.end(), [&input](const SsdPort& port) { return port.name == input && port.direction == PortDirection::kInput; });
        if (!IsVisualizerInput(input) || !declared) {
            Error({component.name, input}, "The ground-truth input " + Quoted(input) + " of the visualizer " + name + " is not one of its inputs.",
                  R"(Name an input of the visualizer, e.g. "OSMPIn[1]", or remove the attribute groundTruthInput to use the first SensorView input.)");
        }
    }

    void CheckParameters(const SsdComponent& component) {
        std::set<std::string> parameter_names;
        for (const SsdParameter& parameter : component.parameters) {
            CheckParameter(parameter, component.name, !parameter_names.insert(parameter.name).second);
        }
    }

    void CheckParameter(const SsdParameter& parameter, const std::string& component, const bool is_duplicate) {
        const Subject subject {component, "", parameter.name, std::nullopt};
        const std::string what = "the parameter " + Quoted(parameter.name) + " of " + Quoted(component);
        if (is_duplicate) {
            Error(subject, "The value of " + what + " is set more than once.", "Remove all values of the parameter but one.");
        }
        if (!IsValidValue(parameter)) {
            std::string hint = "Write a number.";
            if (parameter.type == ParameterType::kBoolean) {
                hint = "Write true or false.";
            } else if (parameter.type == ParameterType::kInteger) {
                hint = "Write a whole number between -2147483648 and 2147483647.";
            }
            Error(subject, "The value " + Quoted(parameter.value) + " of " + what + " is not a valid " + ParameterTypeName(parameter.type) + " value.", hint);
        }
        if (parameter.is_path && parameter.type != ParameterType::kString) {
            Error(subject, "The value of " + what + " is marked as a path but is not a String value.", "Remove the parameter from the component's list of path parameters.");
        }
    }

    const SsdPort* FindPort(const cosim::PortRef& ref, const char* role, const std::size_t index) {
        const auto found = components_.find(ref.node);
        const std::string connection = "Connection " + std::to_string(index + 1);
        if (found == components_.end()) {
            Error({"", "", "", index}, connection + " " + role + " at the unknown component " + Quoted(ref.node) + ".",
                  "Correct the component name of the connection, or remove the connection.");
            return nullptr;
        }
        const std::vector<SsdPort>& ports = found->second->ports;
        const auto port = std::find_if(ports.begin(), ports.end(), [&ref](const SsdPort& item) { return item.name == ref.port; });
        if (port == ports.end()) {
            Error({"", "", "", index}, connection + " " + role + " at the unknown port " + Quoted(ref.port) + " of " + Quoted(ref.node) + ".",
                  "Declare the port as connectors of the component, or remove the connection.");
            return nullptr;
        }
        return &*port;
    }

    void CheckConnections() {
        std::map<std::pair<std::string, std::string>, std::size_t> inputs;
        for (std::size_t i = 0; i < document_->connections.size(); ++i) {
            const cosim::ModelConnection& connection = document_->connections[i];
            const std::string text = Quoted(connection.from.node) + "." + connection.from.port + " -> " + Quoted(connection.to.node) + "." + connection.to.port;
            const SsdPort* from = FindPort(connection.from, "starts", i);
            const SsdPort* to = FindPort(connection.to, "ends", i);
            if (from != nullptr && from->direction != PortDirection::kOutput) {
                Error({"", "", "", i}, "The connection " + text + " starts at an input.", "Connect an output to an input.");
            }
            if (to != nullptr && to->direction != PortDirection::kInput) {
                Error({"", "", "", i}, "The connection " + text + " ends at an output.", "Connect an output to an input.");
            }
            if (++inputs[{connection.to.node, connection.to.port}] == 2) {
                Error({connection.to.node, connection.to.port, "", i}, "The input " + Quoted(connection.to.node) + "." + connection.to.port + " has more than one connection.",
                      "Each input accepts exactly one producer; remove all connections into it but one. A visualizer has a separate input per stream.");
            }
        }
    }

    const SsdDocument* document_;
    std::map<std::string, const SsdComponent*> components_;  ///< By name, for the connections; the first of duplicate names.
    std::string source_;
    std::vector<ValidationIssue> issues_;
};

}  // namespace

std::optional<double> ParseReal(const std::string_view text) {
    const std::string_view number = WithoutPlus(text);
    double value = 0.0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
    if (number.empty() || error != std::errc() || end != number.data() + number.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int32_t> ParseInteger(const std::string_view text) {
    const std::string_view number = WithoutPlus(text);
    std::int32_t value = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
    if (number.empty() || error != std::errc() || end != number.data() + number.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<bool> ParseBoolean(const std::string_view text) {
    if (text == "true" || text == "1") {
        return true;
    }
    if (text == "false" || text == "0") {
        return false;
    }
    return std::nullopt;
}

std::vector<ValidationIssue> ValidateDocumentIssues(const SsdDocument& document, const std::string& source) { return Validator(document, source).Run(); }

std::vector<report::Report> ValidateDocument(const SsdDocument& document, const std::string& source) {
    std::vector<ValidationIssue> issues = ValidateDocumentIssues(document, source);
    std::vector<report::Report> reports;
    reports.reserve(issues.size());
    for (ValidationIssue& issue : issues) {
        reports.push_back(std::move(issue.report));
    }
    return reports;
}

}  // namespace vecosim::ssp
