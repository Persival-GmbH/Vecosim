// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_ENGINE_ENGINE_TEST_SUPPORT_H_
#define VECOSIM_TESTS_ENGINE_ENGINE_TEST_SUPPORT_H_

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "cosim/rational.h"
#include "cosim/system_model.h"
#include "osi/trace_writer.h"
#include "ssp/ssd_document.h"

namespace vecosim::engine::test {

/// @return A variant of Vecosim's test FMU, e.g. "TestSource" (built in tests/fmus).
inline std::filesystem::path TestFmu(const std::string& name) { return std::filesystem::path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu"); }

/// A step size, e.g. Step("1/10").
inline cosim::Rational Step(const std::string& text) {
    const auto step = cosim::Rational::Parse(text);
    if (!step) {
        throw std::invalid_argument("no step size: " + text);
    }
    return *step;
}

/// An FMU node with a variant of the test FMU, a step size and parameters.
inline cosim::NodeModel FmuNode(std::string name, const std::string& fmu, const std::string& step, std::vector<cosim::ParameterValue> parameters = {}) {
    cosim::NodeModel node;
    node.name = std::move(name);
    node.kind = cosim::NodeKind::kFmu;
    node.source = TestFmu(fmu);
    node.step_size = Step(step);
    node.parameters = std::move(parameters);
    return node;
}

/// A Real parameter, e.g. RealParameter("error_at", 0.3).
inline cosim::ParameterValue RealParameter(std::string name, const double value) { return cosim::ParameterValue {std::move(name), value, false}; }

/// A trace writer node writing to a folder.
inline cosim::NodeModel TraceWriterNode(std::string name, const std::filesystem::path& folder) {
    cosim::NodeModel node;
    node.name = std::move(name);
    node.kind = cosim::NodeKind::kTraceWriter;
    node.parameters.push_back(cosim::ParameterValue {std::string(ssp::kTraceWriterOutputFolder), folder.u8string(), true});
    return node;
}

/// A visualizer node; its inputs are OSMPIn[1], OSMPIn[2], ...
inline cosim::NodeModel VisualizerNode(std::string name, std::optional<std::string> ground_truth_input = std::nullopt) {
    cosim::NodeModel node;
    node.name = std::move(name);
    node.kind = cosim::NodeKind::kVisualizer;
    node.ground_truth_input = std::move(ground_truth_input);
    return node;
}

/// A connection by names.
inline cosim::ModelConnection Connect(std::string from_node, std::string from_port, std::string to_node, std::string to_port) {
    return cosim::ModelConnection {cosim::PortRef {std::move(from_node), std::move(from_port)}, cosim::PortRef {std::move(to_node), std::move(to_port)}};
}

/// A connection to the input of a trace writer.
inline cosim::ModelConnection Record(std::string from_node, std::string from_port, std::string writer) {
    return Connect(std::move(from_node), std::move(from_port), std::move(writer), std::string(ssp::kTraceWriterInput));
}

/// A system with a stop time.
inline cosim::SystemModel System(std::vector<cosim::NodeModel> nodes, std::vector<cosim::ModelConnection> connections, const std::string& stop_time) {
    cosim::SystemModel system;
    system.name = "test_system";
    system.nodes = std::move(nodes);
    system.connections = std::move(connections);
    system.stop_time = Step(stop_time);
    return system;
}

/// @return The files in a folder, sorted by name; none if the folder does not exist.
inline std::vector<std::filesystem::path> FilesIn(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    if (!std::filesystem::exists(folder)) {
        return files;
    }
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

/// @return The content of a file.
inline std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/// @return The messages of a binary trace file, read without parsing them.
inline std::vector<std::string> ReadRawFrames(const std::filesystem::path& path) {
    const std::string bytes = ReadFile(path);
    std::vector<std::string> frames;
    std::size_t position = 0;
    while (position + osi::kTraceFrameLengthSize <= bytes.size()) {
        std::uint32_t size = 0;
        for (std::size_t i = 0; i < osi::kTraceFrameLengthSize; ++i) {
            size |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[position + i])) << (8U * i);
        }
        position += osi::kTraceFrameLengthSize;
        if (position + size > bytes.size()) {
            break;
        }
        frames.push_back(bytes.substr(position, size));
        position += size;
    }
    return frames;
}

}  // namespace vecosim::engine::test

#endif  // VECOSIM_TESTS_ENGINE_ENGINE_TEST_SUPPORT_H_
