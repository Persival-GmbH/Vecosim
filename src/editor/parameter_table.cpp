// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/parameter_table.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace vecosim::editor {

namespace {

ParameterRow SsdRow(const ssp::SsdParameter& parameter) {
    ParameterRow row;
    row.name = parameter.name;
    row.type = TypeName(parameter.type);
    row.value_type = parameter.type;
    row.value = parameter.value;
    row.modified = true;
    row.is_path = parameter.is_path;
    return row;
}

}  // namespace

std::string TypeName(const fmi::VariableType type) {
    switch (type) {
        case fmi::VariableType::kReal:
            return "Real";
        case fmi::VariableType::kInteger:
            return "Integer";
        case fmi::VariableType::kBoolean:
            return "Boolean";
        case fmi::VariableType::kString:
            return "String";
        case fmi::VariableType::kEnumeration:
            return "Enumeration";
    }
    return "Real";
}

ssp::ParameterType ValueType(const fmi::VariableType type) {
    switch (type) {
        case fmi::VariableType::kReal:
            return ssp::ParameterType::kReal;
        case fmi::VariableType::kInteger:
        case fmi::VariableType::kEnumeration:
            return ssp::ParameterType::kInteger;
        case fmi::VariableType::kBoolean:
            return ssp::ParameterType::kBoolean;
        case fmi::VariableType::kString:
            return ssp::ParameterType::kString;
    }
    return ssp::ParameterType::kReal;
}

std::string TypeName(const ssp::ParameterType type) {
    switch (type) {
        case ssp::ParameterType::kReal:
            return "Real";
        case ssp::ParameterType::kInteger:
            return "Integer";
        case ssp::ParameterType::kBoolean:
            return "Boolean";
        case ssp::ParameterType::kString:
            return "String";
    }
    return "Real";
}

std::vector<ParameterRow> ParameterRows(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface) {
    std::vector<ParameterRow> rows;
    if (fmu_interface == nullptr) {
        std::transform(component.parameters.begin(), component.parameters.end(), std::back_inserter(rows), SsdRow);
        return rows;
    }
    std::set<std::string> known;
    for (const auto& parameter : fmu_interface->parameters) {
        known.insert(parameter.name);
        ParameterRow row;
        row.name = parameter.name;
        row.type = TypeName(parameter.type);
        row.value_type = ValueType(parameter.type);
        row.default_value = parameter.start;
        row.description = parameter.description;
        const auto set =
            std::find_if(component.parameters.begin(), component.parameters.end(), [&parameter](const ssp::SsdParameter& value) { return value.name == parameter.name; });
        if (set != component.parameters.end()) {
            row.value = set->value;
            row.modified = true;
            // Decided without the user: marked in the file, or guessed from the FMU, so that a new value is
            // saved as a path with its vc:Path.
            row.is_path = set->is_path || (parameter.looks_like_path && row.value_type == ssp::ParameterType::kString);
        } else {
            row.value = parameter.start.value_or(std::string());
            row.is_path = parameter.looks_like_path;
        }
        rows.push_back(std::move(row));
    }
    for (const auto& parameter : component.parameters) {
        if (known.count(parameter.name) == 0) {
            ParameterRow row = SsdRow(parameter);
            row.unknown_to_fmu = true;
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

}  // namespace vecosim::editor
