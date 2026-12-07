// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_MODEL_DESCRIPTION_H_
#define VECOSIM_FMI_MODEL_DESCRIPTION_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vecosim::fmi {

/// FMI standard version of an FMU.
enum class FmiVersion : std::uint8_t {
    kFmi2,  ///< FMI 2.0 (supported).
    kFmi3   ///< FMI 3.0 (recognized, not supported yet).
};

/// Causality of a model variable (FMI 2.0 section 2.2.7).
enum class Causality : std::uint8_t { kParameter, kCalculatedParameter, kInput, kOutput, kLocal, kIndependent };

/// Variability of a model variable (FMI 2.0 section 2.2.7).
enum class Variability : std::uint8_t { kConstant, kFixed, kTunable, kDiscrete, kContinuous };

/// Base type of a scalar variable.
enum class VariableType : std::uint8_t { kReal, kInteger, kBoolean, kString, kEnumeration };

/**
 * @brief The OSMP annotation of one binary variable part (`<osmp:osmp-binary-variable>`).
 */
struct OsmpBinaryAnnotation {
    std::string name;       ///< Name of the binary variable, e.g. "OSMPSensorViewIn".
    std::string role;       ///< "base.lo", "base.hi" or "size".
    std::string mime_type;  ///< e.g. "application/x-open-simulation-interface; type=SensorView; version=3.8.0".
};

/**
 * @brief A scalar variable of the model description.
 */
struct Variable {
    std::string name;                                    ///< Unique name, e.g. "OSMPSensorViewIn.base.lo".
    std::uint32_t value_reference = 0;                   ///< Value reference, unique per base type.
    VariableType type = VariableType::kReal;             ///< Base type.
    Causality causality = Causality::kLocal;             ///< Causality; "local" if not given.
    Variability variability = Variability::kContinuous;  ///< Variability; "continuous" if not given.
    std::optional<std::string> start;                    ///< Start value as written in the file, parsed by its user.
    std::optional<OsmpBinaryAnnotation> osmp;            ///< The net.pmsf.osmp annotation of the variable, if any.
    std::string description;                             ///< description attribute; may be empty.
};

/**
 * @brief Default experiment of the FMU. Values are kept as text, so that step sizes can later be converted into exact
 * rationals.
 */
struct DefaultExperiment {
    std::optional<std::string> start_time;  ///< startTime attribute.
    std::optional<std::string> stop_time;   ///< stopTime attribute.
    std::optional<std::string> tolerance;   ///< tolerance attribute.
    std::optional<std::string> step_size;   ///< stepSize attribute.
};

/**
 * @brief The `<CoSimulation>` element of an FMI 2.0 model description.
 */
struct CoSimulation {
    std::string model_identifier;                              ///< File name of the binary without extension.
    bool needs_execution_tool = false;                         ///< The FMU needs an external tool.
    bool can_handle_variable_communication_step_size = false;  ///< Step size may change between steps.
    bool can_interpolate_inputs = false;                       ///< Input derivatives can be set.
    std::uint32_t max_output_derivative_order = 0;             ///< Highest output derivative order.
    bool can_run_asynchronously = false;                       ///< canRunAsynchronuously (spelled so in FMI 2.0).
    bool can_be_instantiated_only_once_per_process = false;    ///< Only one instance per process.
    bool can_not_use_memory_management_functions = false;      ///< Ignores the memory callbacks.
    bool can_get_and_set_fmu_state = false;                    ///< Supports fmi2Get/SetFMUstate.
    bool can_serialize_fmu_state = false;                      ///< Supports FMU state serialization.
    bool provides_directional_derivative = false;              ///< Supports fmi2GetDirectionalDerivative.
};

/**
 * @brief A log category the FMU offers (`<LogCategories>`).
 */
struct LogCategory {
    std::string name;         ///< Category name, e.g. "OSMP".
    std::string description;  ///< Description; may be empty.
};

/**
 * @brief The model-level OSMP annotation (`<VendorAnnotations><Tool name="net.pmsf.osmp"><osmp:osmp .../>`).
 */
struct OsmpAnnotation {
    std::string version;      ///< OSMP version, e.g. "1.6.0".
    std::string osi_version;  ///< OSI version the FMU was built against, e.g. "3.8.0"; may be empty.
};

/**
 * @brief Content of an FMI 2.0 `modelDescription.xml` that Vecosim needs.
 */
struct ModelDescription {
    FmiVersion fmi_version = FmiVersion::kFmi2;       ///< FMI version.
    std::string model_name;                           ///< modelName attribute.
    std::string guid;                                 ///< guid attribute (FMI 3.0: instantiationToken).
    std::string description;                          ///< description attribute; may be empty.
    std::string generation_tool;                      ///< generationTool attribute; may be empty.
    std::string variable_naming_convention = "flat";  ///< "flat" or "structured".
    std::optional<CoSimulation> co_simulation;        ///< Present if the FMU supports Co-Simulation.
    bool has_model_exchange = false;                  ///< The FMU (also) supports Model Exchange.
    DefaultExperiment default_experiment;             ///< Default experiment; all values empty if absent.
    std::vector<LogCategory> log_categories;          ///< Offered log categories.
    std::optional<OsmpAnnotation> osmp;               ///< The model-level OSMP annotation, if any.
    std::vector<Variable> variables;                  ///< All scalar variables in file order.
};

/// Largest `modelDescription.xml` that is read, in bytes; protects against damaged or malicious FMUs.
constexpr std::uintmax_t kMaxModelDescriptionSize = 64ULL * 1024 * 1024;

/**
 * @brief Parses the text of a `modelDescription.xml`.
 *
 * Only FMI 2.0 is supported; an FMI 3.0 description is recognized and rejected with a hint.
 *
 * @param xml The XML text.
 * @param source Report source for errors, usually the FMU file.
 * @return The model description.
 * @throws LoadError if the XML is malformed, required attributes are missing or invalid, or the FMI version is not
 * supported.
 */
ModelDescription ParseModelDescription(std::string_view xml, const std::string& source);

/**
 * @brief Reads and parses a `modelDescription.xml` file.
 * @param path Path of the file.
 * @param source Report source for errors, usually the FMU file.
 * @return The model description.
 * @throws LoadError if the file cannot be read, is larger than kMaxModelDescriptionSize or is invalid (see
 * ParseModelDescription()).
 */
ModelDescription ReadModelDescription(const std::filesystem::path& path, const std::string& source);

/**
 * @brief Finds a variable by name.
 * @param model_description The model description.
 * @param name The variable name.
 * @return The variable, or nullptr if there is none.
 */
const Variable* FindVariable(const ModelDescription& model_description, std::string_view name);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_MODEL_DESCRIPTION_H_
