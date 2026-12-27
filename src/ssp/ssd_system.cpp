// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_system.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "cosim/cosim_error.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_validation.h"
#include "ssp/ssd_writer.h"

namespace vecosim::ssp {

namespace {

/// 10^18 is the largest power of ten in 64 bits.
constexpr int kMaxDecimalDigits = 18;
/// Enough for the shortest form of any double.
constexpr std::size_t kDoubleTextSize = 32;
constexpr std::int64_t kTen = 10;

// The value of text that ValidateDocument() accepted; throws if it did not (a contract violation of the caller).
template <typename T>
T Checked(const std::optional<T>& value, const std::string& source, const std::string& what) {
    if (!value) {
        cosim::ThrowConfigurationError(source, what + " is not valid.", "Correct the value in the system.");
    }
    return *value;
}

cosim::ParameterValue ToParameterValue(const SsdParameter& parameter, const std::string& source) {
    cosim::ParameterValue value;
    value.name = parameter.name;
    value.is_path = parameter.is_path;
    const std::string what = "The value of the parameter \"" + parameter.name + "\"";
    switch (parameter.type) {
        case ParameterType::kReal:
            value.value = Checked(ParseReal(parameter.value), source, what);
            break;
        case ParameterType::kInteger:
            value.value = Checked(ParseInteger(parameter.value), source, what);
            break;
        case ParameterType::kBoolean:
            value.value = Checked(ParseBoolean(parameter.value), source, what);
            break;
        case ParameterType::kString:
            value.value = parameter.value;
            break;
    }
    return value;
}

cosim::NodeModel ToNodeModel(const SsdComponent& component, const std::string& source) {
    cosim::NodeModel node;
    node.name = component.name;
    node.kind = component.kind;
    if (!component.source.empty()) {
        node.source = ToFilesystemPath(component.source);
    }
    if (component.step_size) {
        node.step_size = Checked(cosim::Rational::Parse(*component.step_size), source, "The step size of \"" + component.name + "\"");
    }
    for (const SsdParameter& parameter : component.parameters) {
        node.parameters.push_back(ToParameterValue(parameter, source));
    }
    if (component.geometry) {
        const SsdGeometry& geometry = *component.geometry;
        const std::string what = "The position of \"" + component.name + "\"";
        node.geometry = cosim::Geometry {Checked(ParseReal(geometry.x1), source, what), Checked(ParseReal(geometry.y1), source, what),
                                         Checked(ParseReal(geometry.x2), source, what), Checked(ParseReal(geometry.y2), source, what)};
    }
    node.ground_truth_input = component.ground_truth_input;
    node.exclude_from_parallel = component.exclude_from_parallel;
    return node;
}

SsdParameter FromParameterValue(const cosim::ParameterValue& value) {
    SsdParameter parameter;
    parameter.name = value.name;
    parameter.is_path = value.is_path;
    std::visit(
        [&parameter](const auto& item) {
            using Type = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<Type, double>) {
                parameter.type = ParameterType::kReal;
                parameter.value = FormatDouble(item);
            } else if constexpr (std::is_same_v<Type, std::int32_t>) {
                parameter.type = ParameterType::kInteger;
                parameter.value = std::to_string(item);
            } else if constexpr (std::is_same_v<Type, bool>) {
                parameter.type = ParameterType::kBoolean;
                parameter.value = item ? "true" : "false";
            } else {
                parameter.type = ParameterType::kString;
                parameter.value = item;
            }
        },
        value.value);
    return parameter;
}

void AddPort(SsdComponent& component, const std::string& port, const PortDirection direction) {
    const bool known = std::any_of(component.ports.begin(), component.ports.end(), [&port](const SsdPort& item) { return item.name == port; });
    if (!known) {
        component.ports.push_back(SsdPort {port, direction});
    }
}

SsdComponent FromNodeModel(const cosim::NodeModel& node) {
    SsdComponent component;
    component.name = node.name;
    component.kind = node.kind;
    if (node.kind == cosim::NodeKind::kFmu && !node.source.empty()) {
        component.source = NormalizePath(node.source.generic_u8string());
    }
    if (node.step_size) {
        component.step_size = node.step_size->ToString();
    }
    for (const cosim::ParameterValue& value : node.parameters) {
        component.parameters.push_back(FromParameterValue(value));
    }
    if (node.geometry) {
        component.geometry = SsdGeometry {FormatDouble(node.geometry->x1), FormatDouble(node.geometry->y1), FormatDouble(node.geometry->x2), FormatDouble(node.geometry->y2)};
    }
    component.ground_truth_input = node.ground_truth_input;
    component.exclude_from_parallel = node.exclude_from_parallel;
    if (node.ground_truth_input) {
        // The model keeps only connected ports; the ground-truth input is a port of the visualizer as well.
        AddPort(component, *node.ground_truth_input, PortDirection::kInput);
    }
    return component;
}

}  // namespace

cosim::SystemModel ToSystemModel(const SsdDocument& document, const std::string& source) {
    for (const report::Report& problem : ValidateDocument(document, source)) {
        if (problem.severity == report::Severity::kError) {
            throw cosim::ConfigurationError(problem);
        }
    }
    cosim::SystemModel model;
    model.name = document.name;
    for (const SsdComponent& component : document.components) {
        model.nodes.push_back(ToNodeModel(component, source));
    }
    for (const SsdConnection& connection : document.connections) {
        model.connections.push_back(cosim::ModelConnection {connection.from, connection.to});
    }
    if (document.experiment.start_time) {
        model.start_time = Checked(cosim::Rational::Parse(*document.experiment.start_time), source, "The start time");
    }
    if (document.experiment.stop_time) {
        model.stop_time = Checked(cosim::Rational::Parse(*document.experiment.stop_time), source, "The stop time");
    }
    model.end_type = document.experiment.end_type.value_or(cosim::EndType::kFirstComponent);
    model.pacing = document.experiment.pacing;
    model.execution = document.experiment.execution.value_or(cosim::ExecutionMode::kSequential);
    return model;
}

SsdDocument FromSystemModel(const cosim::SystemModel& model) {
    SsdDocument document;
    document.name = model.name;
    for (const cosim::NodeModel& node : model.nodes) {
        document.components.push_back(FromNodeModel(node));
    }
    for (const cosim::ModelConnection& connection : model.connections) {
        for (SsdComponent& component : document.components) {
            if (component.name == connection.from.node) {
                AddPort(component, connection.from.port, PortDirection::kOutput);
            }
            if (component.name == connection.to.node) {
                AddPort(component, connection.to.port, PortDirection::kInput);
            }
        }
    }
    document.connections.assign(model.connections.begin(), model.connections.end());
    document.experiment.start_time = FormatDecimal(model.start_time);
    if (model.stop_time) {
        document.experiment.stop_time = FormatDecimal(*model.stop_time);
    }
    document.experiment.end_type = model.end_type;
    document.experiment.pacing = model.pacing;
    if (model.execution != cosim::ExecutionMode::kSequential) {
        document.experiment.execution = model.execution;  // the default is not written
    }
    return document;
}

std::string FormatDecimal(const cosim::Rational& value) {
    if (value.IsInteger()) {
        return std::to_string(value.Numerator());
    }
    std::int64_t rest = value.Denominator();
    int twos = 0;
    int fives = 0;
    while (rest % 2 == 0) {
        rest /= 2;
        ++twos;
    }
    while (rest % 5 == 0) {
        rest /= 5;
        ++fives;
    }
    const int digits = std::max(twos, fives);
    if (rest != 1 || digits > kMaxDecimalDigits) {
        return FormatDouble(value.ToDouble());
    }
    std::int64_t power = 1;
    for (int i = 0; i < digits; ++i) {
        power *= kTen;
    }
    try {
        // value * 10^digits is an integer: the digits of the decimal form.
        const cosim::Rational scaled = value * cosim::Rational(power);
        std::string text = std::to_string(std::llabs(scaled.Numerator()));
        if (text.size() <= static_cast<std::size_t>(digits)) {
            text.insert(0, static_cast<std::size_t>(digits) + 1 - text.size(), '0');
        }
        text.insert(text.size() - static_cast<std::size_t>(digits), 1, '.');
        return (scaled.Numerator() < 0 ? "-" : "") + text;
    } catch (const cosim::RationalOverflow&) {
        return FormatDouble(value.ToDouble());
    }
}

std::string FormatDouble(const double value) {
    std::array<char, kDoubleTextSize> buffer {};
    const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    if (error != std::errc()) {
        return "0";  // Unreachable: the buffer holds the shortest form of every double.
    }
    return {buffer.data(), end};
}

cosim::SystemModel ReadSsd(const std::filesystem::path& ssd, report::Reporter& reporter) { return ToSystemModel(ReadSsdDocument(ssd, reporter), ssd.u8string()); }

void WriteSsd(const cosim::SystemModel& model, const std::filesystem::path& ssd) {
    const SsdDocument document = FromSystemModel(model);
    for (const report::Report& problem : ValidateDocument(document, ssd.u8string())) {
        if (problem.severity == report::Severity::kError) {
            throw cosim::ConfigurationError(problem);
        }
    }
    WriteSsdDocument(document, ssd);
}

}  // namespace vecosim::ssp
