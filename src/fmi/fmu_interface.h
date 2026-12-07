// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_INTERFACE_H_
#define VECOSIM_FMI_FMU_INTERFACE_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fmi/fmu_zip.h"
#include "fmi/model_description.h"
#include "fmi/osmp_ports.h"
#include "report/report.h"

namespace vecosim::fmi {

/**
 * @brief A parameter of an FMU that a system can set (causality "parameter"), without the OSMP port variables.
 */
struct ParameterInfo {
    std::string name;                               ///< Variable name, e.g. "mounting_position_x".
    VariableType type = VariableType::kReal;        ///< Base type.
    Variability variability = Variability::kFixed;  ///< "fixed" or "tunable".
    std::optional<std::string> start;               ///< Default value as written in the model description.
    std::string description;                        ///< description attribute; may be empty.
    bool looks_like_path = false;                   ///< A String parameter that probably names a file or folder (LooksLikePathParameter()).
};

/**
 * @brief Everything the orchestration editor needs to know about one `.fmu` file, read without unpacking it.
 */
struct FmuInterface {
    FmiVersion fmi_version = FmiVersion::kFmi2;    ///< FMI version; FMI 3.0 is only reported.
    std::string model_name;                        ///< modelName attribute.
    std::string model_identifier;                  ///< modelIdentifier of the CoSimulation element; empty without one.
    std::string description;                       ///< description attribute; may be empty.
    std::string generation_tool;                   ///< generationTool attribute; may be empty.
    std::string guid;                              ///< guid (FMI 3.0: instantiationToken).
    std::optional<std::string> default_step_size;  ///< stepSize of the DefaultExperiment as written.
    std::vector<OsmpPort> ports;                   ///< All OSMP ports (FindOsmpPorts()), including configuration ports.
    std::vector<ParameterInfo> parameters;         ///< Settable parameters in file order, without OSMP port variables.
    bool instantiate_once_per_process = false;     ///< canBeInstantiatedOnlyOncePerProcess.
    bool has_binary_for_platform = false;          ///< The archive has binaries/<platform>/<modelIdentifier>.so|.dll for this platform.
    std::vector<std::string> binary_platforms;     ///< Platform folders below binaries/, e.g. "linux64", sorted.
    std::string osi_version;                       ///< OSI version the FMU declares (DeclaredOsiVersion()); may be empty.
    /// Problems in this order: those of the OSMP ports (FindOsmpPorts()), those of CheckOsmpFmu(), a missing binary
    /// (CheckBinaryEntries()); for FMI 3.0 only the Error that it is not supported. The FMU can run if none is an Error.
    std::vector<report::Report> problems;
};

/**
 * @brief Reads the interface of an FMU straight from its ZIP archive: only `modelDescription.xml` is decompressed, the
 * other entries are listed; nothing is written to disk and no binary is loaded.
 *
 * The archive is checked with the same guards and limits as for unpacking (FmuZip), so an FMU that cannot be unpacked
 * is rejected here as well. A model description that FMI 2.0 parsing rejects is an error, except FMI 3.0, whose
 * header (model name, instantiation token, description, generation tool, model identifier) is read and whose
 * interface carries the Error that FMI 3.0 is not supported yet. An FMU without Co-Simulation (Model Exchange only) or
 * without OSMP ports is read and reported in `problems`.
 *
 * Thread-safe: may run on any thread.
 *
 * @param fmu Path of the `.fmu` file; also the report source.
 * @param limits Size limits.
 * @return The interface.
 * @throws LoadError if the file is no readable ZIP archive, fails a guard, has no `modelDescription.xml` or an invalid
 * one.
 */
FmuInterface ReadFmuInterface(const std::filesystem::path& fmu, const ExtractionLimits& limits = ExtractionLimits());

/**
 * @brief Builds the interface from a parsed model description and the list of archive entries; the part of
 * ReadFmuInterface() after reading the archive, also usable for an unpacked FMU.
 * @param model_description The model description.
 * @param entries Generic relative paths of all archive entries, folders with a trailing `/` (CheckBinaryEntries()).
 * @param source Report source, the FMU file.
 * @return The interface.
 */
FmuInterface MakeFmuInterface(const ModelDescription& model_description, const std::vector<std::string>& entries, const std::string& source);

/**
 * @brief Guesses whether a String parameter names a file or folder, as FMI 2.0 cannot mark path parameters.
 *
 * True if the name ends in the word "path", "file", "folder", "dir", "directory" or "xosc" (ignoring case; the whole
 * name, after `_`, `-` or `.`, or a capitalized camel-case part: "trace_path", "ConfigFile", but not "profile"), or the default value contains a path separator or ends in a file
 * extension that starts with a letter (e.g. "scenario.xosc", but not "1.5").
 *
 * @param name The parameter name.
 * @param start The default value; may be empty.
 * @return The guess.
 */
bool LooksLikePathParameter(std::string_view name, std::string_view start);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_INTERFACE_H_
