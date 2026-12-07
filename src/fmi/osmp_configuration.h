// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_OSMP_CONFIGURATION_H_
#define VECOSIM_FMI_OSMP_CONFIGURATION_H_

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "fmi/fmu.h"
#include "fmi/osmp_exchange.h"
#include "fmi/osmp_ports.h"
#include "report/report.h"
#include "report/reporter.h"

namespace vecosim::fmi {

/**
 * @brief Chooses the sensor view configuration an FMU gets in reply to its request.
 *
 * This is the place for a decision by the connected source, once sources can be configured. OSMP defines no
 * configuration input for sources, so Vecosim v1.0 uses no chooser and passes every request back unchanged.
 *
 * @param request_port The request port, e.g. "OSMPSensorViewInConfigRequest".
 * @param request The requested configuration (a serialized osi3::SensorViewConfiguration); never null.
 * @return The configuration to set (a serialized osi3::SensorViewConfiguration); null or empty: the request itself.
 */
using SensorViewConfigurationChooser = std::function<cosim::OsiBufferPtr(const OsmpPort& request_port, const cosim::OsiBufferPtr& request)>;

/// Settings of ConfigureSensorViews().
struct SensorViewConfigurationOptions {
    SensorViewConfigurationChooser chooser;                     ///< Chooses the configuration; empty: the request is passed back.
    std::size_t max_message_size = kDefaultMaxOsmpMessageSize;  ///< Largest accepted request in bytes.
};

/**
 * @brief Performs the OSMP sensor view configuration handshake of one FMU.
 *
 * To be called in the initialization mode, after the FMU's parameters are set (the request may depend on them) and
 * before ExitInitializationMode(). For every configuration request port with its configuration port, in port order:
 * 1. the request (`...InConfigRequest`) is read and copied (ReadOsmpOutput());
 * 2. the configuration is chosen: the request itself, unless the chooser returns another one;
 * 3. the configuration is written to `...InConfig` (WriteOsmpInput());
 * 4. the request is read once more: by the OSMP specification it now has to contain the configuration that was set.
 *
 * The handshake needs no further rounds: once a configuration is set, the request only mirrors it, so there is
 * nothing left to negotiate.
 *
 * Reported to the reporter, with the FMU instance as source:
 * - Info: the configuration that was set;
 * - Info: the FMU requests nothing (address or size 0); its configuration stays empty;
 * - Info, Warning: the OSI version of the request differs from Vecosim's; a request of another minor version is
 *   passed back all the same, with the fields Vecosim does not know;
 * - Warning: the request is not a valid osi3::SensorViewConfiguration (it is passed back all the same);
 * - Warning: after the configuration is set, the request does not contain it or cannot be read.
 *
 * A request without its configuration port is skipped; CheckConfigurationPorts() reports it when the FMU is loaded.
 *
 * @param fmu The FMU, in the initialization mode.
 * @param ports The FMU's OSMP ports (FindOsmpPorts()).
 * @param time Simulation start time, stored in the buffers.
 * @param reporter Receives the reports.
 * @param options Chooser and size limit.
 * @return The configurations that were set. The FMU reads them until it has left the initialization mode: keep them
 * until ExitInitializationMode() has returned.
 * @throws FmuError if an FMI call fails, the FMU provides an invalid request (see ReadOsmpOutput()), or the request
 * uses another OSI major version. The configurations set so far are then released, and their ports are reset
 * to "no configuration" (address and size 0), so the FMU holds no address of released memory.
 */
[[nodiscard]] std::vector<cosim::OsiBufferPtr> ConfigureSensorViews(Fmu& fmu, const std::vector<OsmpPort>& ports, const cosim::Rational& time, report::Reporter& reporter,
                                                                    const SensorViewConfigurationOptions& options = {});

/**
 * @brief Reports the ports for the initial ground truth (`OSMPGroundTruthInit`), which Vecosim v1.0 does not serve.
 *
 * No source provides ground truth before the first step, so the parameter keeps its start value: address and size 0,
 * "no ground truth", which an OSMP FMU has to handle. Nothing is written to the FMU.
 *
 * @param ports The FMU's OSMP ports.
 * @param source Report source: the node or the FMU file.
 * @return An Info for every ground truth initialization port.
 */
std::vector<report::Report> CheckGroundTruthInitPorts(const std::vector<OsmpPort>& ports, const std::string& source);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_OSMP_CONFIGURATION_H_
