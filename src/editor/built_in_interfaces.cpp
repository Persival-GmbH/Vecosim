// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/built_in_interfaces.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "osi/osi_message_type.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor {

namespace {

fmi::OsmpPort Input(std::string name) {
    fmi::OsmpPort port;
    port.name = std::move(name);
    port.kind = fmi::OsmpPortKind::kInput;
    return port;
}

// Built-ins are part of Vecosim: nothing to load, so they count as available on every platform.
fmi::FmuInterface BuiltIn(std::string model_name, std::string description) {
    fmi::FmuInterface built_in;
    built_in.model_name = std::move(model_name);
    built_in.description = std::move(description);
    built_in.generation_tool = "Vecosim";
    built_in.has_binary_for_platform = true;
    return built_in;
}

}  // namespace

std::string VisualizerInputName(const std::size_t index) { return "OSMPIn[" + std::to_string(index + 1) + "]"; }

fmi::FmuInterface TraceWriterInterface() {
    fmi::FmuInterface trace_writer = BuiltIn("Trace Writer", "Writes the connected OSI stream to a trace file.");
    trace_writer.ports.push_back(Input(std::string(ssp::kTraceWriterInput)));
    fmi::ParameterInfo output_folder;
    output_folder.name = std::string(ssp::kTraceWriterOutputFolder);
    output_folder.type = fmi::VariableType::kString;
    output_folder.variability = fmi::Variability::kFixed;
    output_folder.description = "Folder the trace file is written to.";
    output_folder.looks_like_path = true;
    trace_writer.parameters.push_back(std::move(output_folder));
    return trace_writer;
}

fmi::FmuInterface VisualizerInterface(const std::size_t input_count) {
    fmi::FmuInterface visualizer = BuiltIn("Visualizer", "Shows the connected GroundTruth, SensorView and SensorData streams in the 3D view.");
    visualizer.ports.reserve(input_count);
    for (std::size_t index = 0; index < input_count; ++index) {
        visualizer.ports.push_back(Input(VisualizerInputName(index)));
    }
    return visualizer;
}

fmi::FmuInterface BuiltInInterface(const cosim::NodeKind kind, const std::size_t visualizer_inputs) {
    switch (kind) {
        case cosim::NodeKind::kTraceWriter:
            return TraceWriterInterface();
        case cosim::NodeKind::kVisualizer:
            return VisualizerInterface(visualizer_inputs);
        case cosim::NodeKind::kFmu:
            break;
    }
    throw std::invalid_argument("BuiltInInterface: an FMU has no built-in interface");
}

bool AcceptsMessageType(const cosim::NodeKind kind, const std::string_view message_type) {
    const std::optional<osi::OsiMessageType> type = osi::MessageTypeFromName(message_type);
    switch (kind) {
        case cosim::NodeKind::kTraceWriter:
            return type.has_value();
        case cosim::NodeKind::kVisualizer:
            return type == osi::OsiMessageType::kGroundTruth || type == osi::OsiMessageType::kSensorView || type == osi::OsiMessageType::kSensorData;
        case cosim::NodeKind::kFmu:
            break;
    }
    return false;
}

}  // namespace vecosim::editor
