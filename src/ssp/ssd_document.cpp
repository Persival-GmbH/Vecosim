// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_document.h"

#include <algorithm>
#include <sstream>
#include <tuple>
#include <utility>

#include "pugixml.hpp"

namespace vecosim::ssp {

namespace {

constexpr std::string_view kEndTimeText = "end-time";
constexpr std::string_view kFirstComponentText = "first-component";
constexpr std::string_view kRealTimeLimitedText = "real-time-limited";
constexpr std::string_view kUnlimitedText = "unlimited";
constexpr std::string_view kSequentialText = "sequential";
constexpr std::string_view kParallelText = "parallel";
constexpr std::string_view kOpenMcxEndTime = "end_time";
constexpr std::string_view kOpenMcxFirstComponent = "first_component";

std::string_view LocalName(const pugi::xml_node& node) {
    const std::string_view name = node.name();
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

/// Changes an existing attribute of the child element `local_name` of the annotations of the type; removes it if
/// @p value has none. The fragment is parsed and printed again as one line, as the reader stores it.
bool UpdateAnnotationAttribute(std::vector<ForeignElement>& annotations, const std::string_view type, const std::string_view local_name, const char* attribute,
                               const std::optional<std::string>& value) {
    bool changed = false;
    for (ForeignElement& annotation : annotations) {
        pugi::xml_document fragment;
        if (!fragment.load_buffer(annotation.xml.data(), annotation.xml.size())) {
            continue;
        }
        const pugi::xml_node root = fragment.document_element();
        if (root.attribute("type").value() != type) {
            continue;
        }
        for (pugi::xml_node child : root.children()) {
            pugi::xml_attribute existing = child.attribute(attribute);
            if (child.type() != pugi::node_element || LocalName(child) != local_name || existing.empty()) {
                continue;
            }
            if (value) {
                existing.set_value(value->c_str());
            } else {
                child.remove_attribute(existing);
            }
            std::ostringstream text;
            fragment.save(text, "", pugi::format_raw | pugi::format_no_declaration, pugi::encoding_utf8);
            if (text.str() != annotation.xml) {
                annotation.xml = text.str();
                changed = true;
            }
        }
    }
    return changed;
}

}  // namespace

std::string_view ComponentType(const cosim::NodeKind kind) {
    switch (kind) {
        case cosim::NodeKind::kTraceWriter:
            return kTraceWriterComponentType;
        case cosim::NodeKind::kVisualizer:
            return kVisualizerComponentType;
        case cosim::NodeKind::kTracePlayer:
            return kTracePlayerComponentType;
        case cosim::NodeKind::kFmu:
            break;
    }
    return kFmuComponentType;
}

std::string_view BuiltInSource(const cosim::NodeKind kind) {
    switch (kind) {
        case cosim::NodeKind::kTraceWriter:
            return kTraceWriterSource;
        case cosim::NodeKind::kVisualizer:
            return kVisualizerSource;
        case cosim::NodeKind::kTracePlayer:
            return kTracePlayerSource;
        case cosim::NodeKind::kFmu:
            break;
    }
    return {};
}

std::string_view BuiltInPathParameter(const cosim::NodeKind kind) {
    switch (kind) {
        case cosim::NodeKind::kTraceWriter:
            return kTraceWriterOutputFolder;
        case cosim::NodeKind::kTracePlayer:
            return kTracePlayerTraceFile;
        case cosim::NodeKind::kVisualizer:
        case cosim::NodeKind::kFmu:
            break;
    }
    return {};
}

std::string_view EndTypeText(const cosim::EndType end_type) { return end_type == cosim::EndType::kEndTime ? kEndTimeText : kFirstComponentText; }

std::optional<cosim::EndType> ParseEndType(const std::string_view text) {
    if (text == kEndTimeText) {
        return cosim::EndType::kEndTime;
    }
    if (text == kFirstComponentText) {
        return cosim::EndType::kFirstComponent;
    }
    return std::nullopt;
}

std::string_view PacingText(const cosim::PacingMode pacing) { return pacing == cosim::PacingMode::kUnlimited ? kUnlimitedText : kRealTimeLimitedText; }

std::optional<cosim::PacingMode> ParsePacing(const std::string_view text) {
    if (text == kRealTimeLimitedText) {
        return cosim::PacingMode::kRealTimeLimited;
    }
    if (text == kUnlimitedText) {
        return cosim::PacingMode::kUnlimited;
    }
    return std::nullopt;
}

std::string_view ExecutionText(const cosim::ExecutionMode execution) { return execution == cosim::ExecutionMode::kParallel ? kParallelText : kSequentialText; }

std::optional<cosim::ExecutionMode> ParseExecution(const std::string_view text) {
    if (text == kSequentialText) {
        return cosim::ExecutionMode::kSequential;
    }
    if (text == kParallelText) {
        return cosim::ExecutionMode::kParallel;
    }
    return std::nullopt;
}

bool IsConfigurationPort(std::string_view port) {
    if (!port.empty() && port.back() == ']') {
        const std::size_t index = port.rfind('[');
        if (index == std::string_view::npos) {
            return false;
        }
        port = port.substr(0, index);
    }
    const auto ends_with = [port](const std::string_view suffix) { return port.size() > suffix.size() && port.substr(port.size() - suffix.size()) == suffix; };
    return port.substr(0, 4) == "OSMP" && (ends_with("Config") || ends_with("ConfigRequest"));
}

bool SetOpenMcxStepSize(SsdComponent& component, const std::optional<std::string>& step_size) {
    return UpdateAnnotationAttribute(component.foreign.annotations, kOpenMcxComponentType, "Component", "deltaTime", step_size);
}

bool SetOpenMcxEndType(SsdExperiment& experiment, const cosim::EndType end_type) {
    const std::string_view text = end_type == cosim::EndType::kEndTime ? kOpenMcxEndTime : kOpenMcxFirstComponent;
    return UpdateAnnotationAttribute(experiment.foreign.annotations, kOpenMcxTaskType, "Task", "endType", std::string(text));
}

SsdConnection::SsdConnection(cosim::PortRef from_port, cosim::PortRef to_port) : cosim::ModelConnection {std::move(from_port), std::move(to_port)} {}

SsdConnection::SsdConnection(cosim::ModelConnection connection) : cosim::ModelConnection(std::move(connection)) {}

bool operator==(const ForeignAttribute& lhs, const ForeignAttribute& rhs) { return lhs.name == rhs.name && lhs.value == rhs.value; }

bool operator==(const ForeignElement& lhs, const ForeignElement& rhs) { return lhs.name == rhs.name && lhs.xml == rhs.xml; }

bool operator==(const ForeignContent& lhs, const ForeignContent& rhs) {
    return lhs.attributes == rhs.attributes && lhs.elements == rhs.elements && lhs.annotations == rhs.annotations;
}

bool operator==(const SsdPort& lhs, const SsdPort& rhs) { return lhs.name == rhs.name && lhs.direction == rhs.direction && lhs.connectors == rhs.connectors; }

bool operator==(const SsdParameter& lhs, const SsdParameter& rhs) {
    return std::tie(lhs.name, lhs.type, lhs.value, lhs.is_path) == std::tie(rhs.name, rhs.type, rhs.value, rhs.is_path) && lhs.foreign == rhs.foreign &&
           lhs.value_attributes == rhs.value_attributes;
}

bool operator==(const SsdGeometry& lhs, const SsdGeometry& rhs) {
    return std::tie(lhs.x1, lhs.y1, lhs.x2, lhs.y2) == std::tie(rhs.x1, rhs.y1, rhs.x2, rhs.y2) && lhs.attributes == rhs.attributes;
}

bool operator==(const SsdComponent& lhs, const SsdComponent& rhs) {
    return std::tie(lhs.name, lhs.kind, lhs.source, lhs.step_size, lhs.ground_truth_input, lhs.exclude_from_parallel) ==
               std::tie(rhs.name, rhs.kind, rhs.source, rhs.step_size, rhs.ground_truth_input, rhs.exclude_from_parallel) &&
           lhs.ports == rhs.ports && lhs.geometry == rhs.geometry && lhs.parameters == rhs.parameters && lhs.foreign == rhs.foreign &&
           lhs.other_connectors == rhs.other_connectors && lhs.parameter_binding == rhs.parameter_binding && lhs.parameter_set == rhs.parameter_set;
}

bool operator==(const SsdExperiment& lhs, const SsdExperiment& rhs) {
    return std::tie(lhs.start_time, lhs.stop_time, lhs.end_type, lhs.pacing, lhs.execution) == std::tie(rhs.start_time, rhs.stop_time, rhs.end_type, rhs.pacing, rhs.execution) &&
           lhs.foreign == rhs.foreign;
}

bool operator==(const SsdConnection& lhs, const SsdConnection& rhs) {
    return std::tie(lhs.from.node, lhs.from.port, lhs.to.node, lhs.to.port) == std::tie(rhs.from.node, rhs.from.port, rhs.to.node, rhs.to.port) && lhs.parts == rhs.parts;
}

bool operator==(const SsdIgnoredConnection& lhs, const SsdIgnoredConnection& rhs) {
    return std::tie(lhs.start_element, lhs.start_connector, lhs.end_element, lhs.end_connector) ==
               std::tie(rhs.start_element, rhs.start_connector, rhs.end_element, rhs.end_connector) &&
           lhs.foreign == rhs.foreign;
}

bool operator==(const SsdDocument& lhs, const SsdDocument& rhs) {
    return lhs.name == rhs.name && lhs.components == rhs.components && lhs.connections == rhs.connections && lhs.ignored_connections == rhs.ignored_connections &&
           lhs.experiment == rhs.experiment && lhs.root_foreign == rhs.root_foreign && lhs.system_foreign == rhs.system_foreign;
}

}  // namespace vecosim::ssp
