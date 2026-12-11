// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_CHECKS_H_
#define VECOSIM_EDITOR_SYSTEM_CHECKS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "cosim/system_model.h"
#include "editor/system_view.h"
#include "ssp/ssd_document.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {

/**
 * @brief Whether a connection may be made, and why not.
 */
struct ConnectCheck {
    bool allowed = false;  ///< The connection may be made.
    std::string reason;    ///< Why not, for the status bar, e.g. "SensorData cannot feed a SensorView input."; empty if allowed.
    /// Index into ssp::SsdDocument::connections of the connection into the input that the new one replaces.
    std::optional<std::size_t> replaces;
    bool adds_visualizer_input = false;  ///< The input is the visualizer's free input, which the connection adds.
};

/**
 * @brief Returns the name of the visualizer input that a new stream gets: the one after its last input, or the next
 * unused number if a hand-written file numbers them otherwise (the canvas shows it as the free slot; inputs grow and
 * shrink with their connections).
 * @param visualizer The visualizer component.
 * @return E.g. "OSMPIn[3]" for a visualizer with two inputs.
 */
std::string FreeVisualizerInput(const ssp::SsdComponent& visualizer);

/**
 * @brief Checks whether an output may be connected to an input, with the same rules as
 * CheckSystem(), for highlighting while a connection is dragged.
 *
 * Refused: unknown components or ports; a connection from an input or to an output; a component connected to itself;
 * an existing connection; an output that already feeds the visualizer; message types that do not fit: an FMU input
 * that declares another type than the output (an empty type on either side fits: generic FMUs such as trace file
 * writers declare none); a visualizer input for other types than GroundTruth, SensorView and SensorData; a
 * trace writer for an output without a known OSI type. Types of FMUs whose interface has not been read yet are
 * not checked. Allowed: an occupied input, whose connection is replaced, the visualizer's free input
 * (FreeVisualizerInput()), and connections that close a cycle (one-step delay).
 *
 * @param document The system.
 * @param interfaces The FMU interfaces read so far.
 * @param from The output.
 * @param to The input.
 * @return The result.
 */
ConnectCheck CanConnect(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& from, const cosim::PortRef& to);

/**
 * @brief Checks a system with the FMU interfaces read so far: ssp::ValidateDocumentIssues(), then
 * what needs the interfaces.
 *
 * - Error: a connection whose message types do not fit (rules of CanConnect()); a connected port that the FMU does not
 *   have (any longer); a parameter whose type differs from the FMU's variable (Integer may set an Enumeration); more
 *   than one component of an FMU that can be instantiated only once per process; a trace player whose trace file is
 *   not set, does not exist, is no `.osi` or `.mcap` file, or is an `.osi` file whose name does not name its type.
 * - Warning: an FMU input without connection (the FMU receives empty input); an unconnected port that the FMU
 *   does not have; a parameter the FMU does not list (it may still be a settable input variable); a trace writer
 *   whose input is not connected (it records nothing); a trace player whose output is not connected.
 * - Info: no visualizer (a run shows nothing).
 *
 * FMUs whose interface is missing contribute nothing, and ports and parameters of an FMU whose interface has an Error
 * (e.g. FMI 3.0) are not compared; problems of the FMU files themselves are listed by CollectProblems().
 *
 * @param document The system.
 * @param interfaces The FMU interfaces read so far.
 * @param source Report source, usually the SSD file.
 * @return The problems in document order.
 */
std::vector<ssp::ValidationIssue> CheckSystem(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const std::string& source);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_CHECKS_H_
