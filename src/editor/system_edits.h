// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_EDITS_H_
#define VECOSIM_EDITOR_SYSTEM_EDITS_H_

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "cosim/system_model.h"
#include "editor/system_layout.h"
#include "editor/system_view.h"
#include "fmi/fmu_interface.h"
#include "osi/trace_file_name.h"
#include "ssp/ssd_document.h"

/**
 * @file
 * @brief The edits of the orchestration editor as pure functions: each takes a document and returns
 * the edited copy, or throws EditError and leaves the document as it was. They keep the structural rules of
 * ssp::ValidateDocument(): unique names, one connection per input, at most one visualizer, visualizer
 * inputs "OSMPIn[1]" to "OSMPIn[n]" that grow and shrink with their connections, and a ground-truth input that is one of
 * them.
 */

namespace vecosim::editor {

/**
 * @brief An edit that cannot be made, with a message for the status bar and a hint.
 */
class EditError : public std::runtime_error {
   public:
    /**
     * @brief Creates the error.
     * @param message What cannot be done and why.
     * @param hint How to do it instead.
     */
    EditError(const std::string& message, std::string hint);

    /**
     * @brief Returns the hint.
     * @return How to do it instead.
     */
    [[nodiscard]] const std::string& Hint() const { return hint_; }

   private:
    std::string hint_;
};

/**
 * @brief Tells why a text cannot be a component name.
 * @param document The system.
 * @param name The proposed name.
 * @param current The component's current name, which the new name may equal; empty for a new component.
 * @return The reason, e.g. that it is used already; no value if the name is allowed.
 */
std::optional<std::string> NameProblem(const ssp::SsdDocument& document, const std::string& name, const std::string& current = {});

/**
 * @brief Returns an unused component name from a base: the base itself, else the base with "_2", "_3" and so on.
 * Dots and control characters in the base become underscores; an empty base becomes "Component".
 * @param document The system.
 * @param base E.g. an FMU's model identifier, "Lidar".
 * @return E.g. "Lidar" or "Lidar_2".
 */
std::string UniqueComponentName(const ssp::SsdDocument& document, std::string_view base);

/**
 * @brief Adds an FMU component named after its model identifier (UniqueComponentName()) with the OSMP inputs and
 * outputs of its interface, at a canvas position. It gets no step size (the FMU's default applies) and no
 * parameter values (the defaults apply). An FMU that cannot run is added as well; CheckSystem() and the FMU's problems
 * say why.
 * @param document The system.
 * @param fmu Absolute path of the FMU (generic format).
 * @param fmu_interface The FMU's interface.
 * @param position Top-left corner on the canvas.
 * @param size Drawn size of the node.
 * @return The edited system; the new component is the last.
 */
ssp::SsdDocument AddFmu(const ssp::SsdDocument& document, const std::string& fmu, const fmi::FmuInterface& fmu_interface, const CanvasPoint& position,
                        const CanvasSize& size = kDefaultNodeSize);

/**
 * @brief Adds a built-in node: a visualizer without inputs ("Visualizer"; inputs come with connections), a trace
 * writer ("TraceWriter") with the input "OSMPIn" and the output folder, or a trace player ("TracePlayer") with the
 * output "OSMPOut" and no trace file yet.
 * @param document The system.
 * @param kind kVisualizer, kTraceWriter or kTracePlayer (a trace player without a trace file, "TracePlayer").
 * @param position Top-left corner on the canvas.
 * @param size Drawn size of the node.
 * @param output_folder Trace writer only: absolute output folder (e.g. the system folder's "output"); empty sets none.
 * @return The edited system; the new component is the last.
 * @throws EditError for a second visualizer or kFmu.
 */
ssp::SsdDocument AddBuiltIn(const ssp::SsdDocument& document, cosim::NodeKind kind, const CanvasPoint& position, const CanvasSize& size = kDefaultNodeSize,
                            const std::string& output_folder = {});

/**
 * @brief Removes components and connections; the connections of removed components go with them, as do ignored
 * connections that refer to them. Visualizer inputs left without connection are removed and the rest renumbered, with
 * the ground-truth input following its input.
 * @param document The system.
 * @param components Names of the components to remove.
 * @param connections Indices into ssp::SsdDocument::connections to remove.
 * @return The edited system.
 * @throws EditError for an unknown component or index.
 */
ssp::SsdDocument Remove(const ssp::SsdDocument& document, const std::vector<std::string>& components, const std::vector<std::size_t>& connections);

/**
 * @brief Renames a component and updates every connection that refers to it.
 * @param document The system.
 * @param from The current name.
 * @param to The new name (NameProblem()).
 * @return The edited system.
 * @throws EditError for an unknown component or a name that is not allowed.
 */
ssp::SsdDocument Rename(const ssp::SsdDocument& document, const std::string& from, const std::string& to);

/**
 * @brief Renames the system.
 * @param document The system.
 * @param name The new name; it must not be empty or contain control characters.
 * @return The edited system.
 * @throws EditError for a name that is not allowed.
 */
ssp::SsdDocument SetSystemName(const ssp::SsdDocument& document, const std::string& name);

/**
 * @brief Moves components to canvas positions: their `ssd:ElementGeometry` gets the position and the drawn size; other
 * attributes of the geometry are kept, and a component already at its position keeps its geometry text. Use one
 * merge key per drag, so that a drag is one undo step.
 * @param document The system.
 * @param positions Top-left corner per component name.
 * @param sizes Drawn size per component name; a missing one keeps the size of the current geometry, else kDefaultNodeSize.
 * @return The edited system.
 * @throws EditError for an unknown component.
 */
ssp::SsdDocument Move(const ssp::SsdDocument& document, const std::map<std::string, CanvasPoint>& positions, const std::map<std::string, CanvasSize>& sizes);

/**
 * @brief Connects an output to an input if CanConnect() allows it: a connection into an occupied input replaces the
 * old one at its place; the visualizer's free input (FreeVisualizerInput()) is added.
 * @param document The system.
 * @param interfaces The FMU interfaces read so far, for the message types.
 * @param from The output.
 * @param to The input.
 * @return The edited system.
 * @throws EditError with CanConnect()'s reason.
 */
ssp::SsdDocument Connect(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from, const cosim::PortRef& to);

/**
 * @brief Connects an output to the visualizer's free input, which is added.
 * @param document The system.
 * @param interfaces The FMU interfaces read so far.
 * @param from The output.
 * @return The edited system.
 * @throws EditError if there is no visualizer or Connect() refuses.
 */
ssp::SsdDocument ConnectToVisualizer(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from);

/**
 * @brief Removes a connection, like Remove() with this connection only.
 * @param document The system.
 * @param connection Index into ssp::SsdDocument::connections.
 * @return The edited system.
 * @throws EditError for an unknown index.
 */
ssp::SsdDocument Disconnect(const ssp::SsdDocument& document, std::size_t connection);

/**
 * @brief Sets a parameter value, adding the binding if there is none; a path parameter stays one if it stays a String.
 * @param document The system.
 * @param component The component.
 * @param name The parameter name.
 * @param type The value type.
 * @param value The value as text; a path is absolute (generic format).
 * @return The edited system.
 * @throws EditError for an unknown component, a value that is not of the type or one with control characters.
 */
ssp::SsdDocument SetParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name, ssp::ParameterType type, const std::string& value);

/**
 * @brief Removes a parameter value, so that the FMU's default applies; nothing happens if it has none.
 * @param document The system.
 * @param component The component.
 * @param name The parameter name.
 * @return The edited system.
 * @throws EditError for an unknown component.
 */
ssp::SsdDocument ResetParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name);

/**
 * @brief Marks a String parameter value as a path or not, which decides whether it is saved relative to the system
 * file.
 * @param document The system.
 * @param component The component.
 * @param name The parameter name; it needs a String value.
 * @param is_path Whether it is a path.
 * @return The edited system.
 * @throws EditError for an unknown component, a parameter without value or one that is not a String.
 */
ssp::SsdDocument SetPathParameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name, bool is_path);

/**
 * @brief Sets the step size of an FMU and the OpenMCx step size it may have been read from
 * (ssp::SetOpenMcxStepSize(); a fraction is written there as a decimal, ssp::FormatDecimal()). An empty step size
 * removes OpenMCx's as well; on reading, OpenMCx's common step size then applies again, if the file has one.
 * @param document The system.
 * @param component The FMU or trace player component.
 * @param text Seconds as a decimal or a fraction, e.g. "0.1" or "1/30"; empty for the FMU's default, or the rate of
 *        the trace for a trace player.
 * @return The edited system.
 * @throws EditError for an unknown component, a trace writer or visualizer, or a text that is not a positive number.
 */
ssp::SsdDocument SetStepSize(const ssp::SsdDocument& document, const std::string& component, const std::string& text);

/**
 * @brief Chooses the visualizer input that provides the ground truth.
 * @param document The system.
 * @param visualizer The visualizer component.
 * @param input One of its inputs; no value for the default (the first SensorView input, else the first input).
 * @return The edited system.
 * @throws EditError for an unknown visualizer or input.
 */
ssp::SsdDocument SetGroundTruthInput(const ssp::SsdDocument& document, const std::string& visualizer, const std::optional<std::string>& input);

/**
 * @brief Excludes an FMU from the parallel execution mode, so that it is always stepped alone, or includes it again.
 * @param document The system.
 * @param component The FMU component.
 * @param excluded Whether it is excluded.
 * @return The edited system.
 * @throws EditError for an unknown component or one that is not an FMU.
 */
ssp::SsdDocument SetExcludedFromParallelExecution(const ssp::SsdDocument& document, const std::string& component, bool excluded);

/**
 * @brief Sets the start and stop time, the end type, the pacing mode and the execution mode of the system; OpenMCx's
 * end type, if the file has one, is set to the effective end type (no value: first component), see
 * ssp::SetOpenMcxEndType().
 * @param document The system.
 * @param settings The settings; its foreign content is ignored, the document's is kept.
 * @return The edited system.
 * @throws EditError if a time is not a number or the stop time is not after the start time.
 */
ssp::SsdDocument SetExperiment(const ssp::SsdDocument& document, const ssp::SsdExperiment& settings);

/**
 * @brief Records an output: adds a trace writer named after the producer ("Record_<component>") and
 * connects the output to it.
 * @param document The system.
 * @param interfaces The FMU interfaces read so far.
 * @param output The output to record.
 * @param position Top-left corner of the trace writer on the canvas.
 * @param size Drawn size of the trace writer.
 * @param output_folder Absolute output folder; empty sets none.
 * @return The edited system.
 * @throws EditError if the output cannot be recorded (CanConnect()).
 */
ssp::SsdDocument RecordOutput(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& output, const CanvasPoint& position,
                              const CanvasSize& size = kDefaultNodeSize, const std::string& output_folder = {});

/**
 * @brief Records every stream the visualizer shows: adds one trace writer per connected visualizer
 * input, connected to the input's producer, unless a trace writer records that output already. The trace writers are
 * placed below each other, starting at a canvas position.
 * @param document The system.
 * @param interfaces The FMU interfaces read so far.
 * @param visualizer The visualizer.
 * @param position Top-left corner of the first trace writer on the canvas.
 * @param size Drawn size of a trace writer; the next one is placed one size and a gap below.
 * @param output_folder Absolute output folder; empty sets none.
 * @return The edited system; unchanged if every shown stream is recorded already.
 * @throws EditError for an unknown component or one that is not a visualizer.
 */
ssp::SsdDocument RecordVisualizedStreams(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const std::string& visualizer, const CanvasPoint& position,
                                         const CanvasSize& size = kDefaultNodeSize, const std::string& output_folder = {});

/**
 * @brief Sets the output folder of a trace writer, a path parameter saved relative to the system file.
 * @param document The system.
 * @param writer The trace writer.
 * @param folder Absolute folder (generic format); empty removes it, which leaves the trace writer without a folder.
 * @return The edited system.
 * @throws EditError for an unknown component, one that is not a trace writer, or a folder with control characters.
 */
ssp::SsdDocument SetOutputFolder(const ssp::SsdDocument& document, const std::string& writer, const std::string& folder);

/**
 * @brief Sets the trace file of a trace player, a path parameter saved relative to the system file.
 * @param document The system.
 * @param player The trace player.
 * @param file Absolute trace file (generic format); empty removes it, which leaves the trace player without a file.
 * @return The edited system.
 * @throws EditError for an unknown component, one that is not a trace player, or a path with control characters.
 */
ssp::SsdDocument SetTraceFile(const ssp::SsdDocument& document, const std::string& player, const std::string& file);

/**
 * @brief Sets the file format of a trace writer.
 * @param document The system.
 * @param writer The trace writer.
 * @param format kBinary removes the parameter "format" (the default); kMcap sets it to "mcap".
 * @return The edited system.
 * @throws EditError for an unknown component or one that is not a trace writer.
 */
ssp::SsdDocument SetTraceFormat(const ssp::SsdDocument& document, const std::string& writer, osi::TraceFileFormat format);

/**
 * @brief Sets the channel (topic) of an MCAP trace that a trace player plays.
 * @param document The system.
 * @param player The trace player.
 * @param channel The topic; empty removes it, so the only OSI channel of the file is played.
 * @return The edited system.
 * @throws EditError for an unknown component, one that is not a trace player, or a channel with control characters.
 */
ssp::SsdDocument SetTraceChannel(const ssp::SsdDocument& document, const std::string& player, const std::string& channel);

/**
 * @brief Returns the default output folder of the trace writers of a saved system: the folder "output" next to
 * its system file.
 * @param ssd The system file, absolute.
 * @return The absolute folder (generic format).
 */
std::string DefaultOutputFolder(const std::filesystem::path& ssd);

/**
 * @brief Gives every trace writer without an output folder the given folder, as a path parameter; trace writers
 * with a folder keep it. Used when a system is saved to a new file (SystemEditor::SaveAs()).
 * @param document The system.
 * @param folder Absolute folder (generic format), usually DefaultOutputFolder(); empty changes nothing.
 * @return The edited system; equal to the input if every trace writer has a folder.
 * @throws EditError for a folder with control characters.
 */
ssp::SsdDocument FillMissingOutputFolders(const ssp::SsdDocument& document, const std::string& folder);

/**
 * @brief Points an FMU component to another FMU file, e.g. after the FMU was moved ("Locate FMU..."); ports, parameters
 * and connections stay; CompareInterface() tells what differs from the new file's interface.
 * @param document The system.
 * @param component The FMU component.
 * @param fmu Absolute path of the FMU (generic format).
 * @return The edited system.
 * @throws EditError for an unknown or built-in component, or an empty path.
 */
ssp::SsdDocument SetFmuSource(const ssp::SsdDocument& document, const std::string& component, const std::string& fmu);

/**
 * @brief The difference between an FMU component's ports in the SSD and its FMU's current interface.
 */
struct InterfaceDiff {
    std::vector<ssp::SsdPort> added;               ///< OSMP inputs and outputs of the FMU that the component lacks, in interface order.
    std::vector<std::string> removed;              ///< Ports of the component that the FMU does not have (any longer).
    std::vector<std::size_t> dropped_connections;  ///< Indices into ssp::SsdDocument::connections of the removed ports' connections.

    /// Whether the ports differ.
    [[nodiscard]] bool Changed() const { return !added.empty() || !removed.empty(); }
};

/**
 * @brief Compares an FMU component with its FMU's interface: a port is kept if the FMU has an input or output of the
 * same name and direction, or, for OSMP configuration variables, a port of that name.
 * @param document The system.
 * @param component The FMU component.
 * @param fmu_interface The interface.
 * @return The difference.
 * @throws EditError for an unknown component.
 */
InterfaceDiff CompareInterface(const ssp::SsdDocument& document, const std::string& component, const fmi::FmuInterface& fmu_interface);

/**
 * @brief Updates an FMU component to its FMU's interface after the FMU changed (CompareInterface()): removed ports go
 * with their connections, added ports are appended; kept ports keep their place and foreign content.
 * @param document The system.
 * @param component The FMU component.
 * @param fmu_interface The interface.
 * @return The edited system.
 * @throws EditError for an unknown component or a built-in node.
 */
ssp::SsdDocument ReloadInterface(const ssp::SsdDocument& document, const std::string& component, const fmi::FmuInterface& fmu_interface);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_EDITS_H_
