// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_VIEW_H_
#define VECOSIM_EDITOR_SYSTEM_VIEW_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cosim/rational.h"
#include "cosim/system_model.h"
#include "fmi/fmu_interface.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor {

/// The interfaces read so far, by FMU path as in ssp::SsdComponent::source; FMUs not read yet are missing.
using InterfaceMap = std::map<std::string, std::shared_ptr<const fmi::FmuInterface>>;

/**
 * @brief One row of a node on the canvas: a logical OSMP port, never its three SSD connectors.
 */
struct PortView {
    std::string name;                                           ///< Port name, e.g. "OSMPSensorViewIn".
    ssp::PortDirection direction = ssp::PortDirection::kInput;  ///< Input (left) or output (right).
    /// OSI message type, e.g. "SensorView": declared by the FMU, or for an input of a built-in node the type of the
    /// connected output; empty if unknown.
    std::string message_type;
    bool connected = false;     ///< At least one connection starts or ends here.
    bool ground_truth = false;  ///< The visualizer's ground-truth input.
};

/**
 * @brief Returns the display name of a node kind.
 * @param kind The kind.
 * @return "FMU", "Visualizer" or "Trace writer".
 */
std::string KindName(cosim::NodeKind kind);

/**
 * @brief Finds a component by name.
 * @param document The system.
 * @param name The component name.
 * @return The component, or nullptr.
 */
const ssp::SsdComponent* FindComponent(const ssp::SsdDocument& document, const std::string& name);

/**
 * @brief Returns the interface of an FMU component, if read.
 * @param component The component.
 * @param interfaces The interfaces read so far.
 * @return The interface; nullptr for built-ins and FMUs not read (yet).
 */
const fmi::FmuInterface* InterfaceOf(const ssp::SsdComponent& component, const InterfaceMap& interfaces);

/**
 * @brief Returns the OSI message type of a port: an FMU port's type from its interface; for an input of a built-in node
 * the type of the output connected to it.
 * @param document The system.
 * @param interfaces The interfaces read so far.
 * @param port The port.
 * @return The type, e.g. "SensorData"; empty if unknown.
 */
std::string PortMessageType(const ssp::SsdDocument& document, const InterfaceMap& interfaces, const cosim::PortRef& port);

/**
 * @brief Returns the input of a visualizer that provides the ground truth, as the engine chooses it: the
 * configured input if it is connected, else the first connected SensorView input, else the first connected input.
 * @param document The system.
 * @param visualizer The visualizer component.
 * @param interfaces The interfaces read so far (for the message types).
 * @return The input name; no value if no input is connected.
 */
std::optional<std::string> GroundTruthInput(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const InterfaceMap& interfaces);

/**
 * @brief Returns the rows of a node: its OSMP ports in file order with message type, connection state and the
 * ground-truth marker.
 * @param document The system.
 * @param component The component.
 * @param interfaces The interfaces read so far.
 * @return The rows.
 */
std::vector<PortView> PortViews(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const InterfaceMap& interfaces);

/**
 * @brief Describes how often a node runs: its configured step size, else the FMU's default step size, with the
 * rate, e.g. "0.1 s (10 Hz)" or "default 1/30 s (30 Hz)"; built-in nodes are event-driven.
 * @param component The component.
 * @param fmu_interface The FMU's interface; nullptr if not read (yet).
 * @return The text; "default step size" if neither is known.
 */
std::string RateText(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface);

/**
 * @brief Formats the rate of a step size.
 * @param period The step size; must be positive.
 * @return E.g. "10 Hz" for 1/10 s.
 */
std::string FrequencyText(const cosim::Rational& period);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_VIEW_H_
