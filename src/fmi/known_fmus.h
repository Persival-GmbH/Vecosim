// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_KNOWN_FMUS_H_
#define VECOSIM_FMI_KNOWN_FMUS_H_

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fmi/model_description.h"
#include "report/report.h"

namespace vecosim::fmi {

/**
 * @brief A problem with the parameters of an FMU that Vecosim knows, found before the FMU is loaded.
 */
struct KnownFmuProblem {
    report::Severity severity = report::Severity::kError;  ///< Severity.
    std::string parameter;                                 ///< The parameter to change.
    std::string message;                                   ///< What is wrong (without the node name).
    std::string hint;                                      ///< How to fix it.
};

/**
 * @brief Returns the value a String parameter of an FMU has in a run: the system's value, else the FMU's default; no
 * value if the FMU has no such parameter.
 */
using StringParameterValue = std::function<std::optional<std::string>(std::string_view name)>;

/**
 * @brief Whether an FMU is esmini's OSMP FMU, such as the one bundled with Vecosim: the model name "esmini" with
 * the String parameters `xosc_path` and `esmini_args`.
 * @param model_name The modelName of the FMU.
 * @param value_of The values of the FMU's String parameters.
 * @return True for esmini's OSMP FMU.
 */
bool IsEsminiFmu(std::string_view model_name, const StringParameterValue& value_of);

/**
 * @brief The FMUs whose log messages Vecosim knows.
 */
enum class KnownFmu : std::uint8_t {
    kOther,         ///< Any other FMU.
    kEsmini,        ///< esmini's OSMP FMU (IsEsminiFmu()).
    kLidar32Layer,  ///< Persival's lidar model lidar_32layer, bundled with Vecosim.
};

/**
 * @brief Recognizes a known FMU from its model description: esmini by its model name and its String variables
 * `xosc_path` and `esmini_args` (IsEsminiFmu()), the lidar by its model name or its Co-Simulation model identifier
 * `lidar_32layer`. The GUID is not used, so that newer builds are recognized as well.
 * @param model_description The FMU's model description.
 * @return The known FMU; KnownFmu::kOther for all others.
 */
KnownFmu RecognizeFmu(const ModelDescription& model_description);

/**
 * @brief An FMU shipped with Vecosim, as the library of the orchestration editor shows it.
 */
struct KnownBundledFmu {
    KnownFmu fmu = KnownFmu::kOther;  ///< The FMU.
    std::string_view model_name;      ///< The key: its modelName, which is also its model identifier.
    std::string_view display_name;    ///< The name the library shows, e.g. "Lidar 32 layer".
    std::string_view description;     ///< One sentence on what it does.
    std::string_view note;            ///< What it needs to run, e.g. "Requires an NVIDIA GPU"; empty if nothing.
};

/**
 * @brief Finds an FMU shipped with Vecosim in the table of bundled FMUs: esmini and the lidar model
 * `lidar_32layer`. Matched on the model name or the model identifier, never on the GUID, so a newer build of the same
 * model is found as well.
 * @param model_name The modelName of the FMU.
 * @param model_identifier The modelIdentifier of its Co-Simulation interface; may be empty.
 * @return The entry; no value for any other FMU.
 */
std::optional<KnownBundledFmu> FindKnownBundledFmu(std::string_view model_name, std::string_view model_identifier);

/**
 * @brief Returns the hint for a failed step of a known FMU: the bundled lidar model fails its
 * first step when there is no CUDA device, so its step Errors point to the GPU requirement, in addition to the model's
 * own error. It is put before the general hint of the failure.
 * @param fmu The FMU whose step failed.
 * @return The hint; empty for FMUs without one.
 */
std::string_view KnownStepErrorHint(KnownFmu fmu);

/**
 * @brief Returns the severity of a log message of a known FMU: a Warning that only describes how the FMU was
 * built, and that the user cannot act on, becomes an Info. All other messages keep their severity.
 *
 * esmini: "CartesianToGeoPosition is unavailable because esmini was built without USE_PROJ" and "3D model <file> not
 * located, ..." (the bundled esmini has no viewer and no 3D models). Matched on stable parts of the text.
 *
 * @param fmu The FMU that sent the message.
 * @param severity The severity of the message from its FMI status.
 * @param message The message's text, without its log category.
 * @return The severity to report.
 */
report::Severity KnownMessageSeverity(KnownFmu fmu, report::Severity severity, std::string_view message);

/**
 * @brief Checks the parameters of an FMU that Vecosim knows before it is loaded, for the editor's
 * checks and the engine alike.
 *
 * esmini's OSMP FMU needs a scenario: if both `xosc_path` and `esmini_args` are empty, an Error on `xosc_path` with
 * the hint "Set the parameter xosc_path to an OpenSCENARIO file". Other FMUs have no problems here.
 *
 * @param model_name The modelName of the FMU.
 * @param value_of The values of the FMU's String parameters in the run.
 * @return The problems; empty if there are none.
 */
std::vector<KnownFmuProblem> CheckKnownFmuParameters(std::string_view model_name, const StringParameterValue& value_of);

/**
 * @brief Whether an input of this OSI message type is optional, so that an unconnected one is only an Info:
 * TrafficUpdate and TrafficCommandUpdate, which close the loop back to a scenario engine such as esmini.
 * @param message_type The OSI message type of the input, e.g. "TrafficUpdate".
 * @return True for an optional input.
 */
bool IsOptionalInputType(std::string_view message_type);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_KNOWN_FMUS_H_
