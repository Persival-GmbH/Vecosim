// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/model_description.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <type_traits>
#include <utility>

#include "fmi2TypesPlatform.h"
#include "pugixml.hpp"

#include "fmi/load_error.h"

namespace vecosim::fmi {

// The value reference type of the official FMI 2.0 headers, so that values can be passed to the FMU unchanged.
static_assert(std::is_same_v<fmi2ValueReference, unsigned int> && sizeof(fmi2ValueReference) == sizeof(std::uint32_t), "fmi2ValueReference must be a 32-bit unsigned integer");

namespace {

/// Tool name of the OSMP annotations (OSMP specification, "Basic conventions").
constexpr std::string_view kOsmpToolName = "net.pmsf.osmp";

// Name of an element without its namespace prefix, e.g. "osmp-binary-variable" for "osmp:osmp-binary-variable".
std::string_view LocalName(const pugi::xml_node& node) {
    const std::string_view name = node.name();
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

// 1-based line number of a character offset into the text.
std::size_t LineOf(const std::string_view text, const std::ptrdiff_t offset) {
    const std::string_view before = text.substr(0, static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(offset, 0, static_cast<std::ptrdiff_t>(text.size()))));
    return static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n')) + 1;
}

std::optional<std::string> OptionalAttribute(const pugi::xml_node& node, const char* name) {
    const pugi::xml_attribute attribute = node.attribute(name);
    if (!attribute) {
        return std::nullopt;
    }
    return std::string(attribute.value());
}

std::string RequiredAttribute(const pugi::xml_node& node, const char* name, const std::string& source, const std::string& context) {
    const pugi::xml_attribute attribute = node.attribute(name);
    if (!attribute || attribute.value()[0] == '\0') {
        ThrowLoadError(source, "The model description lacks the attribute " + std::string(name) + " of " + context + ".",
                       "The FMU does not follow the FMI standard; ask its supplier for a corrected FMU.");
    }
    return attribute.value();
}

// xs:boolean: "true", "false", "1" or "0".
bool BooleanAttribute(const pugi::xml_node& node, const char* name, const std::string& source) {
    const pugi::xml_attribute attribute = node.attribute(name);
    if (!attribute) {
        return false;
    }
    const std::string_view value = attribute.value();
    if (value == "true" || value == "1") {
        return true;
    }
    if (value == "false" || value == "0") {
        return false;
    }
    ThrowLoadError(source, "The attribute " + std::string(name) + " has the invalid value \"" + std::string(value) + "\"; expected true or false.",
                   "The FMU does not follow the FMI standard; ask its supplier for a corrected FMU.");
}

std::optional<std::uint32_t> ParseUnsigned(const std::string_view text) {
    std::uint32_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc() || last != end || text.empty()) {
        return std::nullopt;
    }
    return value;
}

std::uint32_t UnsignedAttribute(const pugi::xml_node& node, const char* name, const std::string& source, const std::string& context) {
    const std::string text = RequiredAttribute(node, name, source, context);
    const auto value = ParseUnsigned(text);
    if (!value) {
        ThrowLoadError(source, "The attribute " + std::string(name) + " of " + context + " has the invalid value \"" + text + "\"; expected an unsigned integer.",
                       "The FMU does not follow the FMI standard; ask its supplier for a corrected FMU.");
    }
    return *value;
}

Causality ParseCausality(const pugi::xml_node& node, const std::string& source, const std::string& context) {
    const std::string_view value = node.attribute("causality").as_string("local");
    if (value == "parameter") {
        return Causality::kParameter;
    }
    if (value == "calculatedParameter") {
        return Causality::kCalculatedParameter;
    }
    if (value == "input") {
        return Causality::kInput;
    }
    if (value == "output") {
        return Causality::kOutput;
    }
    if (value == "local") {
        return Causality::kLocal;
    }
    if (value == "independent") {
        return Causality::kIndependent;
    }
    ThrowLoadError(source, "The variable " + context + " has the unknown causality \"" + std::string(value) + "\".",
                   "Use one of parameter, calculatedParameter, input, output, local or independent (FMI 2.0).");
}

Variability ParseVariability(const pugi::xml_node& node, const std::string& source, const std::string& context) {
    const std::string_view value = node.attribute("variability").as_string("continuous");
    if (value == "constant") {
        return Variability::kConstant;
    }
    if (value == "fixed") {
        return Variability::kFixed;
    }
    if (value == "tunable") {
        return Variability::kTunable;
    }
    if (value == "discrete") {
        return Variability::kDiscrete;
    }
    if (value == "continuous") {
        return Variability::kContinuous;
    }
    ThrowLoadError(source, "The variable " + context + " has the unknown variability \"" + std::string(value) + "\".",
                   "Use one of constant, fixed, tunable, discrete or continuous (FMI 2.0).");
}

std::optional<VariableType> TypeOfElement(const std::string_view element_name) {
    if (element_name == "Real") {
        return VariableType::kReal;
    }
    if (element_name == "Integer") {
        return VariableType::kInteger;
    }
    if (element_name == "Boolean") {
        return VariableType::kBoolean;
    }
    if (element_name == "String") {
        return VariableType::kString;
    }
    if (element_name == "Enumeration") {
        return VariableType::kEnumeration;
    }
    return std::nullopt;
}

// The <osmp:osmp-binary-variable> inside <Annotations><Tool name="net.pmsf.osmp">, if any.
std::optional<OsmpBinaryAnnotation> ParseOsmpBinaryAnnotation(const pugi::xml_node& annotations) {
    for (const pugi::xml_node tool : annotations.children("Tool")) {
        if (std::string_view(tool.attribute("name").value()) != kOsmpToolName) {
            continue;
        }
        for (const pugi::xml_node child : tool.children()) {
            if (LocalName(child) == "osmp-binary-variable") {
                return OsmpBinaryAnnotation {child.attribute("name").value(), child.attribute("role").value(), child.attribute("mime-type").value()};
            }
        }
    }
    return std::nullopt;
}

Variable ParseVariable(const pugi::xml_node& node, const std::string& source) {
    Variable variable;
    variable.name = RequiredAttribute(node, "name", source, "a ScalarVariable");
    const std::string context = "\"" + variable.name + "\"";
    variable.value_reference = UnsignedAttribute(node, "valueReference", source, "the variable " + context);
    variable.causality = ParseCausality(node, source, context);
    variable.variability = ParseVariability(node, source, context);
    variable.description = node.attribute("description").value();

    bool has_type = false;
    for (const pugi::xml_node child : node.children()) {
        if (child.type() != pugi::node_element) {
            continue;
        }
        const std::string_view child_name = child.name();
        if (child_name == "Annotations") {
            variable.osmp = ParseOsmpBinaryAnnotation(child);
        } else if (const auto type = TypeOfElement(child_name); type && !has_type) {
            variable.type = *type;
            variable.start = OptionalAttribute(child, "start");
            has_type = true;
        }
    }
    if (!has_type) {
        ThrowLoadError(source, "The variable " + context + " has no type (Real, Integer, Boolean, String or Enumeration).",
                       "The FMU does not follow the FMI standard; ask its supplier for a corrected FMU.");
    }
    return variable;
}

CoSimulation ParseCoSimulation(const pugi::xml_node& node, const std::string& source) {
    CoSimulation co_simulation;
    co_simulation.model_identifier = RequiredAttribute(node, "modelIdentifier", source, "CoSimulation");
    co_simulation.needs_execution_tool = BooleanAttribute(node, "needsExecutionTool", source);
    co_simulation.can_handle_variable_communication_step_size = BooleanAttribute(node, "canHandleVariableCommunicationStepSize", source);
    co_simulation.can_interpolate_inputs = BooleanAttribute(node, "canInterpolateInputs", source);
    if (!node.attribute("maxOutputDerivativeOrder").empty()) {
        co_simulation.max_output_derivative_order = UnsignedAttribute(node, "maxOutputDerivativeOrder", source, "CoSimulation");
    }
    co_simulation.can_run_asynchronously = BooleanAttribute(node, "canRunAsynchronuously", source);
    co_simulation.can_be_instantiated_only_once_per_process = BooleanAttribute(node, "canBeInstantiatedOnlyOncePerProcess", source);
    co_simulation.can_not_use_memory_management_functions = BooleanAttribute(node, "canNotUseMemoryManagementFunctions", source);
    co_simulation.can_get_and_set_fmu_state = BooleanAttribute(node, "canGetAndSetFMUstate", source);
    co_simulation.can_serialize_fmu_state = BooleanAttribute(node, "canSerializeFMUstate", source);
    co_simulation.provides_directional_derivative = BooleanAttribute(node, "providesDirectionalDerivative", source);
    return co_simulation;
}

std::optional<OsmpAnnotation> ParseOsmpAnnotation(const pugi::xml_node& vendor_annotations) {
    for (const pugi::xml_node tool : vendor_annotations.children("Tool")) {
        if (std::string_view(tool.attribute("name").value()) != kOsmpToolName) {
            continue;
        }
        for (const pugi::xml_node child : tool.children()) {
            if (LocalName(child) == "osmp") {
                return OsmpAnnotation {child.attribute("version").value(), child.attribute("osi-version").value()};
            }
        }
    }
    return std::nullopt;
}

void CheckFmiVersion(const std::string& fmi_version, const std::string& source) {
    if (fmi_version == "2.0") {
        return;
    }
    if (fmi_version.rfind("3.", 0) == 0) {
        ThrowLoadError(source, "The FMU uses FMI " + fmi_version + ", which Vecosim does not support yet.", "Use an FMI 2.0 Co-Simulation version of the FMU.");
    }
    ThrowLoadError(source, "The FMU uses the unknown FMI version \"" + fmi_version + "\".", "Vecosim supports FMI 2.0 Co-Simulation FMUs.");
}

void ParseModelVariables(const pugi::xml_node& model_variables, const std::string& source, ModelDescription& model_description) {
    for (const pugi::xml_node node : model_variables.children("ScalarVariable")) {
        model_description.variables.push_back(ParseVariable(node, source));
    }
}

}  // namespace

ModelDescription ParseModelDescription(const std::string_view xml, const std::string& source) {
    pugi::xml_document document;
    const pugi::xml_parse_result result = document.load_buffer(xml.data(), xml.size());
    if (!result) {
        ThrowLoadError(source, "The model description is not valid XML (line " + std::to_string(LineOf(xml, result.offset)) + ": " + result.description() + ").",
                       "The FMU is damaged or not an FMU; ask its supplier for a corrected FMU.");
    }
    const pugi::xml_node root = document.child("fmiModelDescription");
    if (!root) {
        ThrowLoadError(source, "The model description has no fmiModelDescription element.", "The file is not an FMI model description; check that the file is an FMU.");
    }

    ModelDescription model_description;
    CheckFmiVersion(RequiredAttribute(root, "fmiVersion", source, "fmiModelDescription"), source);
    model_description.fmi_version = FmiVersion::kFmi2;
    model_description.model_name = RequiredAttribute(root, "modelName", source, "fmiModelDescription");
    model_description.guid = RequiredAttribute(root, "guid", source, "fmiModelDescription");
    model_description.description = root.attribute("description").value();
    model_description.generation_tool = root.attribute("generationTool").value();
    model_description.variable_naming_convention = root.attribute("variableNamingConvention").as_string("flat");

    if (const pugi::xml_node co_simulation = root.child("CoSimulation")) {
        model_description.co_simulation = ParseCoSimulation(co_simulation, source);
    }
    model_description.has_model_exchange = static_cast<bool>(root.child("ModelExchange"));
    if (const pugi::xml_node experiment = root.child("DefaultExperiment")) {
        model_description.default_experiment = DefaultExperiment {OptionalAttribute(experiment, "startTime"), OptionalAttribute(experiment, "stopTime"),
                                                                  OptionalAttribute(experiment, "tolerance"), OptionalAttribute(experiment, "stepSize")};
    }
    for (const pugi::xml_node category : root.child("LogCategories").children("Category")) {
        model_description.log_categories.push_back(LogCategory {RequiredAttribute(category, "name", source, "a log category"), category.attribute("description").value()});
    }
    model_description.osmp = ParseOsmpAnnotation(root.child("VendorAnnotations"));
    ParseModelVariables(root.child("ModelVariables"), source, model_description);
    return model_description;
}

ModelDescription ReadModelDescription(const std::filesystem::path& path, const std::string& source) {
    std::error_code size_error;
    const std::uintmax_t size = std::filesystem::file_size(path, size_error);
    if (!size_error && size > kMaxModelDescriptionSize) {
        ThrowLoadError(source, "The model description is larger than the limit of " + std::to_string(kMaxModelDescriptionSize) + " bytes.",
                       "The FMU is damaged or manipulated; only use FMUs from trusted sources.");
    }
    const std::ifstream file(path, std::ios::binary);
    if (!file) {
        ThrowLoadError(source, "The FMU contains no modelDescription.xml.", "Every FMU has a modelDescription.xml in its root folder; check that the file is an FMU.");
    }
    std::ostringstream text;
    text << file.rdbuf();
    if (file.bad()) {
        ThrowLoadError(source, "The model description cannot be read.", "Check the free disk space and the permissions of the temporary folder.");
    }
    return ParseModelDescription(text.str(), source);
}

const Variable* FindVariable(const ModelDescription& model_description, const std::string_view name) {
    const auto found = std::find_if(model_description.variables.begin(), model_description.variables.end(), [name](const Variable& variable) { return variable.name == name; });
    return found == model_description.variables.end() ? nullptr : &*found;
}

}  // namespace vecosim::fmi
