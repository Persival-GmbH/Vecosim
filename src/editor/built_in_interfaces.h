// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_BUILT_IN_INTERFACES_H_
#define VECOSIM_EDITOR_BUILT_IN_INTERFACES_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "cosim/system_model.h"
#include "fmi/fmu_interface.h"
#include "osi/osi_message_type.h"
#include "osi/trace_file_name.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor {

/**
 * @brief Returns the name of the n-th visualizer input, e.g. "OSMPIn[1]".
 * @param index 0-based input index.
 * @return The input name with a 1-based number.
 */
std::string VisualizerInputName(std::size_t index);

/**
 * @brief Returns the synthesized interface of the trace writer, so that it looks and behaves like an FMU node:
 * the input "OSMPIn" of any message type and the path parameter "output_folder".
 * @return The interface; it has no problems.
 */
fmi::FmuInterface TraceWriterInterface();

/**
 * @brief Returns the synthesized interface of the visualizer: the inputs "OSMPIn[1]" to "OSMPIn[n]" and no
 * parameters. The inputs declare no message type; AcceptsMessageType() says which types they take.
 * @param input_count Number of inputs.
 * @return The interface; it has no problems.
 */
fmi::FmuInterface VisualizerInterface(std::size_t input_count);

/**
 * @brief Returns the synthesized interface of the trace player: the output "OSMPOut", whose message type depends on
 * the trace, the path parameter "trace_file" and the String parameter "channel".
 * @return The interface; it has no problems.
 */
fmi::FmuInterface TracePlayerInterface();

/**
 * @brief Returns the synthesized interface of a built-in node.
 * @param kind kTraceWriter, kVisualizer or kTracePlayer.
 * @param visualizer_inputs Number of inputs of a visualizer; ignored for the trace writer.
 * @return The interface.
 * @throws std::invalid_argument for kFmu, whose interface comes from its file (fmi::ReadFmuInterface()).
 */
fmi::FmuInterface BuiltInInterface(cosim::NodeKind kind, std::size_t visualizer_inputs = 1);

/**
 * @brief Checks whether an input of a built-in node accepts a message type: the visualizer shows GroundTruth,
 * SensorView and SensorData; the trace writer records every OSI message type with a trace file
 * abbreviation. FMU inputs are checked against their declared type instead.
 * @param kind kTraceWriter or kVisualizer; kFmu accepts nothing here.
 * @param message_type The OSI message name of the connected output, e.g. "SensorView"; empty if it declares none.
 * @return True if the type is accepted.
 */
bool AcceptsMessageType(cosim::NodeKind kind, std::string_view message_type);

/**
 * @brief Returns the trace file of a trace player.
 * @param player The trace player.
 * @return The value of its parameter "trace_file" (absolute in memory); empty if it has none.
 */
std::string TraceFileOf(const ssp::SsdComponent& player);

/**
 * @brief Returns the message type a trace player sends, as far as it is known without reading the file: the type in
 * the name of a binary trace file (`.osi`), which follows the OSI trace file naming convention.
 * @param player The trace player.
 * @return The type; no value for an MCAP file, whose channel decides it when the system runs, or for a file whose
 *         name names no type.
 */
std::optional<osi::OsiMessageType> TracePlayerMessageType(const ssp::SsdComponent& player);

/**
 * @brief Checks the trace file of a trace player without reading it.
 * @param player The trace player.
 * @return Why it cannot be played (no file, a missing file, another format, a binary trace without the message type
 *         in its name); no value if it looks playable.
 */
std::optional<std::string> TraceFileProblem(const ssp::SsdComponent& player);

/**
 * @brief Returns the file format a trace writer writes.
 * @param writer The trace writer.
 * @return The format of its parameter "format"; kBinary if it has none; no value for an unknown format.
 */
std::optional<osi::TraceFileFormat> TraceWriterFormat(const ssp::SsdComponent& writer);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_BUILT_IN_INTERFACES_H_
