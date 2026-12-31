// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/built_in_interfaces.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include "osi/osi_message_type.h"
#include "osi/trace_file_name.h"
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
fmi::ParameterInfo StringParameter(std::string name, std::string description, const bool looks_like_path) {
    fmi::ParameterInfo parameter;
    parameter.name = std::move(name);
    parameter.type = fmi::VariableType::kString;
    parameter.variability = fmi::Variability::kFixed;
    parameter.description = std::move(description);
    parameter.looks_like_path = looks_like_path;
    return parameter;
}

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension;
}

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
    trace_writer.parameters.push_back(
        StringParameter(std::string(ssp::kTraceWriterFormat), R"(File format: "osi" for a binary trace (.osi, the default) or "mcap" for a multi channel trace (.mcap).)", false));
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

fmi::FmuInterface TracePlayerInterface() {
    fmi::FmuInterface trace_player = BuiltIn("Trace Player", "Plays the messages of an OSI trace file (.osi or .mcap).");
    fmi::OsmpPort output;
    output.name = std::string(ssp::kTracePlayerOutput);
    output.kind = fmi::OsmpPortKind::kOutput;
    trace_player.ports.push_back(std::move(output));
    trace_player.parameters.push_back(
        StringParameter(std::string(ssp::kTracePlayerTraceFile), "OSI trace file to play: a binary trace (.osi) or a multi channel trace (.mcap).", true));
    trace_player.parameters.push_back(
        StringParameter(std::string(ssp::kTracePlayerChannel), "Channel (topic) of an .mcap trace to play; empty: the only OSI channel of the file.", false));
    return trace_player;
}

fmi::FmuInterface BuiltInInterface(const cosim::NodeKind kind, const std::size_t visualizer_inputs) {
    switch (kind) {
        case cosim::NodeKind::kTracePlayer:
            return TracePlayerInterface();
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
        case cosim::NodeKind::kTracePlayer:  // no inputs
        case cosim::NodeKind::kFmu:
            break;
    }
    return false;
}

std::string TraceFileOf(const ssp::SsdComponent& player) {
    const auto found =
        std::find_if(player.parameters.begin(), player.parameters.end(), [](const ssp::SsdParameter& parameter) { return parameter.name == ssp::kTracePlayerTraceFile; });
    return found == player.parameters.end() ? std::string() : found->value;
}

std::optional<osi::OsiMessageType> TracePlayerMessageType(const ssp::SsdComponent& player) {
    const std::filesystem::path path = std::filesystem::u8path(TraceFileOf(player));
    if (LowerExtension(path) != ".osi") {
        return std::nullopt;
    }
    return osi::MessageTypeFromTraceFileName(path);
}

std::optional<osi::TraceFileFormat> TraceWriterFormat(const ssp::SsdComponent& writer) {
    const auto found =
        std::find_if(writer.parameters.begin(), writer.parameters.end(), [](const ssp::SsdParameter& parameter) { return parameter.name == ssp::kTraceWriterFormat; });
    if (found == writer.parameters.end() || found->value.empty()) {
        return osi::TraceFileFormat::kBinary;
    }
    return osi::TraceFileFormatFromName(found->value);
}

std::optional<std::string> TraceFileProblem(const ssp::SsdComponent& player) {
    const std::string file = TraceFileOf(player);
    if (file.empty()) {
        return "has no trace file";
    }
    const std::filesystem::path path = std::filesystem::u8path(file);
    const std::string extension = LowerExtension(path);
    if (extension != ".osi" && extension != ".mcap") {
        return "plays " + path.filename().u8string() + ", which is no binary (.osi) or multi channel (.mcap) OSI trace file";
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return "plays " + file + ", which does not exist";
    }
    if (extension == ".osi" && !osi::MessageTypeFromTraceFileName(path)) {
        return "plays " + path.filename().u8string() + ", whose name does not say which OSI messages it holds (OSI trace file naming convention, e.g. ..._sv_...osi)";
    }
    return std::nullopt;
}

}  // namespace vecosim::editor
