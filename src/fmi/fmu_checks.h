// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_CHECKS_H_
#define VECOSIM_FMI_FMU_CHECKS_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fmi/fmu_archive.h"
#include "fmi/model_description.h"
#include "fmi/osmp_ports.h"
#include "osi/osi_version_check.h"
#include "report/report.h"

namespace vecosim::fmi {

/**
 * @brief Checks whether an FMU can run as a node of a Vecosim system, before anything is loaded.
 *
 * - Error: the FMU does not support Co-Simulation;
 * - Error: the FMU has no OSMP input or output; configuration ports alone do not count;
 * - Warning: the FMU needs an external execution tool;
 * - Info: the FMU lacks the model-level OSMP annotation;
 * - the OSI version of the FMU compared with Vecosim's (older Info, newer Warning, other major Error);
 * - unpaired configuration ports (CheckConfigurationPorts()).
 *
 * @param model_description The model description.
 * @param ports The FMU's OSMP ports (FindOsmpPorts()).
 * @param source Report source, usually the FMU file.
 * @param built_in OSI version Vecosim is built against.
 * @return All problems found; empty if there are none. The FMU is usable if no report is an Error.
 */
std::vector<report::Report> CheckOsmpFmu(const ModelDescription& model_description, const std::vector<OsmpPort>& ports, const std::string& source,
                                         const osi::OsiVersion& built_in = osi::BuiltInOsiVersion());

/**
 * @brief Checks that an unpacked FMU contains the shared library for a platform.
 * @param archive The unpacked FMU.
 * @param model_description Its model description; without a CoSimulation element, nothing is checked.
 * @param platform The platform, by default the current one.
 * @return An Error naming the expected file and the platforms the FMU has binaries for, or no value.
 */
std::optional<report::Report> CheckBinary(const FmuArchive& archive, const ModelDescription& model_description, Platform platform = CurrentPlatform());

/**
 * @brief Checks that an FMU archive lists the shared library for a platform, without unpacking it; gives the same
 * reports as CheckBinary().
 * @param entries Generic relative paths of all entries of the archive (files and folders), folders with a
 * trailing `/`, e.g. "binaries/linux64/Model.so" or "binaries/win64/".
 * @param model_description Its model description; without a CoSimulation element, nothing is checked.
 * @param source Report source, the FMU file.
 * @param platform The platform, by default the current one.
 * @return An Error naming the expected file and the platforms the FMU has binaries for, or no value.
 */
std::optional<report::Report> CheckBinaryEntries(const std::vector<std::string>& entries, const ModelDescription& model_description, const std::string& source,
                                                 Platform platform = CurrentPlatform());

/**
 * @brief Returns the platform folders below `binaries/` named by archive entries, e.g. "linux64" for
 * "binaries/linux64/Model.so"; a file directly in `binaries/` is no platform folder.
 * @param entries Generic relative paths of the archive entries, folders with a trailing `/`.
 * @return The folder names, sorted and unique.
 */
std::vector<std::string> BinaryPlatformFolders(const std::vector<std::string>& entries);

/**
 * @brief Returns the Error for a model identifier that cannot be used as a file name (IsSafeModelIdentifier()).
 * @param source Report source, the FMU file.
 * @param model_identifier The modelIdentifier attribute.
 * @return The report.
 */
report::Report UnsafeModelIdentifierReport(const std::string& source, std::string_view model_identifier);

/**
 * @brief Returns the OSI version an FMU declares: that of its model-level OSMP annotation, else that of the first port
 * with a version in its MIME type.
 * @param model_description The model description.
 * @param ports The FMU's OSMP ports (FindOsmpPorts()).
 * @return The version as written, or an empty text.
 */
std::string DeclaredOsiVersion(const ModelDescription& model_description, const std::vector<OsmpPort>& ports);

/**
 * @brief Parses an OSI version written as "major.minor.patch" (patch optional).
 * @param text The version text, e.g. "3.8.0".
 * @return The version, or no value if the text is not of that form.
 */
std::optional<osi::OsiVersion> ParseOsiVersion(const std::string& text);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_CHECKS_H_
