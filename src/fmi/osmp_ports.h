// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_OSMP_PORTS_H_
#define VECOSIM_FMI_OSMP_PORTS_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fmi/model_description.h"
#include "osi/osi_message_type.h"
#include "report/reporter.h"

namespace vecosim::fmi {

/// Role of an OSMP binary variable (OSMP specification, "Binary variables" and the per-message conventions).
enum class OsmpPortKind : std::uint8_t {
    kInput,            ///< Input, e.g. OSMPSensorViewIn (causality input).
    kOutput,           ///< Output, e.g. OSMPSensorDataOut (causality output).
    kConfigRequest,    ///< OSMPSensorViewInConfigRequest (causality calculatedParameter), read during initialization.
    kConfig,           ///< OSMPSensorViewInConfig (causality parameter), set during initialization.
    kGroundTruthInit,  ///< OSMPGroundTruthInit (causality parameter).
};

/**
 * @brief A binary OSMP variable of an FMI 2.0 FMU: three Integer variables `<name>.base.lo`, `<name>.base.hi` and
 * `<name>.size`.
 */
struct OsmpPort {
    std::string name;                          ///< Name of the binary variable, e.g. "OSMPSensorViewIn" or "OSMPSensorDataIn[2]".
    OsmpPortKind kind = OsmpPortKind::kInput;  ///< Role, from the causality.
    /// OSI message name, e.g. "SensorView" or "TrafficCommand"; empty if the FMU declares no type (e.g. a generic trace
    /// file writer's "OSIIn").
    std::string message_type;
    std::string osi_version;                           ///< OSI version from the MIME type, else from the FMU's OSMP annotation; may be empty.
    std::array<std::uint32_t, 3> value_references {};  ///< Value references of base.lo, base.hi and size.
};

/**
 * @brief Finds the OSMP binary variables of an FMI 2.0 FMU.
 *
 * Variables named `<name>.base.lo`, `<name>.base.hi` and `<name>.size`, or carrying the `net.pmsf.osmp` annotation,
 * are grouped into ports. A group needs at least one `base` variable or an annotation; a lone `<name>.size` is a normal
 * variable. The message type is taken, in this order, from
 * 1. an OSMP name of the form `OSMP<Message>(In|Out|InConfig|InConfigRequest|Init)`, optionally followed by an array
 *    index `[n]` or a plain number (`OSMPSensorDataIn2`, used by existing FMUs);
 * 2. the annotation's MIME type (`application/x-open-simulation-interface; type=SensorView; version=3.8.0`);
 * 3. a name that is a message name apart from case (`sensorview`).
 *
 * Reported to the reporter, with the FMU as source:
 * - Warning: OSMP name and MIME type disagree (the name wins; e.g. esmini's OSMPTrafficCommandOut declares SensorView);
 * - Warning: no message type can be determined; the port is kept with an empty type;
 * - Warning: the name's direction contradicts the causality, or a variable is not usable as a port (it is skipped);
 * - Error: incomplete or duplicate parts, parts that are not Integer or differ in causality (the port is skipped).
 *
 * @param model_description The model description.
 * @param reporter Receives the problems.
 * @param source Report source, usually the FMU file.
 * @return The ports in the order of their first variable.
 */
std::vector<OsmpPort> FindOsmpPorts(const ModelDescription& model_description, report::Reporter& reporter, const std::string& source);

/**
 * @brief Returns the OSI message type of a MIME type of the form
 * `application/x-open-simulation-interface; type=<Message>; version=<x.y.z>`.
 * @param mime_type The MIME type.
 * @return The value of the `type` parameter, or no value if the MIME type is not an OSI one or has no type.
 */
std::optional<std::string> MessageTypeOfMimeType(std::string_view mime_type);

/**
 * @brief Returns the OSI version of an OSI MIME type (its `version` parameter).
 * @param mime_type The MIME type.
 * @return The version, e.g. "3.8.0", or no value.
 */
std::optional<std::string> OsiVersionOfMimeType(std::string_view mime_type);

/**
 * @brief Maps an OSI message name to the message types Vecosim can display and record.
 * @param message_type The message name, e.g. "SensorData".
 * @return The type, or no value for other messages (e.g. "TrafficCommand").
 */
std::optional<osi::OsiMessageType> ToOsiMessageType(std::string_view message_type);

/**
 * @brief Returns the name of the configuration port that belongs to a configuration request port.
 * @param request_port Name of the request, e.g. "OSMPSensorViewInConfigRequest" or "OSMPSensorViewInConfigRequest[2]".
 * @return The name without "Request", e.g. "OSMPSensorViewInConfig[2]".
 */
std::string ConfigurationPortOfRequest(std::string_view request_port);

/**
 * @brief Returns the name of the configuration request port that belongs to a configuration port.
 * @param configuration_port Name of the configuration, e.g. "OSMPSensorViewInConfig[2]".
 * @return The name with "Request" before the array index, e.g. "OSMPSensorViewInConfigRequest[2]".
 */
std::string RequestPortOfConfiguration(std::string_view configuration_port);

/**
 * @brief Checks the sensor view configuration handshake ports: an `...InConfigRequest` needs its `...InConfig`
 * and vice versa.
 * @param ports The ports of the FMU.
 * @param source Report source, usually the FMU file.
 * @return A Warning for every unpaired configuration port.
 */
std::vector<report::Report> CheckConfigurationPorts(const std::vector<OsmpPort>& ports, const std::string& source);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_OSMP_PORTS_H_
