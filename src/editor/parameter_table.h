// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_PARAMETER_TABLE_H_
#define VECOSIM_EDITOR_PARAMETER_TABLE_H_

#include <optional>
#include <string>
#include <vector>

#include "fmi/fmu_interface.h"
#include "ssp/ssd_document.h"

namespace vecosim::editor {

/**
 * @brief One row of the parameters panel: a parameter of the FMU or a value set in the SSD.
 */
struct ParameterRow {
    std::string name;                                           ///< Parameter name.
    std::string type;                                           ///< "Real", "Integer", "Boolean", "String" or "Enumeration".
    ssp::ParameterType value_type = ssp::ParameterType::kReal;  ///< Type of a value written to the SSD (an Enumeration is an Integer).
    std::string value;                                          ///< The value that applies: set in the SSD, else the default; may be empty.
    std::optional<std::string> default_value;                   ///< The FMU's start value; none if the FMU declares none or is not known.
    bool modified = false;                                      ///< The SSD sets a value, which replaces the default.
    bool is_path = false;         ///< A path: marked in the SSD or guessed from the FMU (fmi::LooksLikePathParameter()); decided automatically, the user cannot unmark it (Reset
                                  ///< removes the value).
    bool unknown_to_fmu = false;  ///< The SSD sets it, but the FMU has no such parameter (only if the interface is known).
    std::string description;      ///< The FMU's description of the parameter; may be empty.
};

/**
 * @brief Returns the display name of a model description variable type.
 * @param type The type.
 * @return E.g. "Real".
 */
std::string TypeName(fmi::VariableType type);

/**
 * @brief Returns the SSD value type of a model description variable type: an Enumeration is written as an Integer.
 * @param type The type.
 * @return The value type.
 */
ssp::ParameterType ValueType(fmi::VariableType type);

/**
 * @brief Returns the display name of an SSD parameter type.
 * @param type The type.
 * @return E.g. "Boolean".
 */
std::string TypeName(ssp::ParameterType type);

/**
 * @brief Returns the rows of a component's parameters for display: first every parameter of the FMU (or built-in) in
 * its order, with the SSD's value where one is set and the default otherwise; then the SSD's values for parameters the
 * interface does not have. Without an interface, only the SSD's values are listed, in file order.
 * @param component The component.
 * @param fmu_interface The interface of the FMU or built-in node; nullptr if not known (yet).
 * @return The rows.
 */
std::vector<ParameterRow> ParameterRows(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_PARAMETER_TABLE_H_
