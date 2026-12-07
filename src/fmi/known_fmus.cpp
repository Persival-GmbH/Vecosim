// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/known_fmus.h"

#include <algorithm>
#include <array>

namespace vecosim::fmi {

namespace {

constexpr std::string_view kEsminiModelName = "esmini";
constexpr std::string_view kEsminiScenario = "xosc_path";
constexpr std::string_view kEsminiArguments = "esmini_args";
constexpr std::string_view kLidarModelName = "lidar_32layer";

/// The FMUs shipped with Vecosim.
constexpr std::array<KnownBundledFmu, 2> kBundledFmus {{
    {KnownFmu::kEsmini, kEsminiModelName, "esmini", "Scenario player for OpenSCENARIO and OpenDRIVE; outputs the ground truth as SensorView.", ""},
    {KnownFmu::kLidar32Layer, kLidarModelName, "Lidar 32 layer", "Model of a generic 32-layer spinning lidar; reads a SensorView and outputs SensorData.",
     "Requires an NVIDIA GPU"},
}};

constexpr std::string_view kLidarStepErrorHint = "The bundled lidar model needs an NVIDIA RTX GPU with a current NVIDIA driver (see the documentation).";

/// A Warning of a known FMU that is reported as an Info: the message starts with `prefix` and contains `part` after it
/// (an empty `part` always matches).
struct InfoWarning {
    KnownFmu fmu;
    std::string_view prefix;
    std::string_view part;
};

/// esmini's Warnings about its build configuration: built without PROJ, and without 3D models (no viewer).
constexpr std::array<InfoWarning, 2> kInfoWarnings {{
    {KnownFmu::kEsmini, "CartesianToGeoPosition is unavailable because esmini was built without USE_PROJ", ""},
    {KnownFmu::kEsmini, "3D model ", " not located"},
}};

bool Matches(const InfoWarning& known, const KnownFmu fmu, const std::string_view message) {
    if (known.fmu != fmu || message.substr(0, known.prefix.size()) != known.prefix) {
        return false;
    }
    return message.find(known.part, known.prefix.size()) != std::string_view::npos;
}

}  // namespace

bool IsEsminiFmu(const std::string_view model_name, const StringParameterValue& value_of) {
    return model_name == kEsminiModelName && value_of(kEsminiScenario).has_value() && value_of(kEsminiArguments).has_value();
}

KnownFmu RecognizeFmu(const ModelDescription& model_description) {
    const auto value_of = [&model_description](const std::string_view name) -> std::optional<std::string> {
        const auto found = std::find_if(model_description.variables.begin(), model_description.variables.end(),
                                        [name](const Variable& variable) { return variable.type == VariableType::kString && variable.name == name; });
        if (found == model_description.variables.end()) {
            return std::nullopt;
        }
        return found->start.value_or(std::string());
    };
    if (IsEsminiFmu(model_description.model_name, value_of)) {
        return KnownFmu::kEsmini;
    }
    const std::string_view model_identifier = model_description.co_simulation ? std::string_view(model_description.co_simulation->model_identifier) : std::string_view();
    if (model_description.model_name == kLidarModelName || model_identifier == kLidarModelName) {
        return KnownFmu::kLidar32Layer;
    }
    return KnownFmu::kOther;
}

std::optional<KnownBundledFmu> FindKnownBundledFmu(const std::string_view model_name, const std::string_view model_identifier) {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
    const auto found = std::find_if(kBundledFmus.begin(), kBundledFmus.end(), [&](const KnownBundledFmu& known) {
        return known.model_name == model_name || (!model_identifier.empty() && known.model_name == model_identifier);
    });
    if (found == kBundledFmus.end()) {
        return std::nullopt;
    }
    return *found;
}

std::string_view KnownStepErrorHint(const KnownFmu fmu) { return fmu == KnownFmu::kLidar32Layer ? kLidarStepErrorHint : std::string_view(); }

report::Severity KnownMessageSeverity(const KnownFmu fmu, const report::Severity severity, const std::string_view message) {
    if (fmu == KnownFmu::kOther || severity != report::Severity::kWarning) {
        return severity;
    }
    const bool known = std::any_of(kInfoWarnings.begin(), kInfoWarnings.end(), [&](const InfoWarning& warning) { return Matches(warning, fmu, message); });
    return known ? report::Severity::kInfo : severity;
}

std::vector<KnownFmuProblem> CheckKnownFmuParameters(const std::string_view model_name, const StringParameterValue& value_of) {
    std::vector<KnownFmuProblem> problems;
    if (model_name != kEsminiModelName) {
        return problems;
    }
    const std::optional<std::string> scenario = value_of(kEsminiScenario);
    const std::optional<std::string> arguments = value_of(kEsminiArguments);
    if (scenario && arguments && scenario->empty() && arguments->empty()) {
        problems.push_back(KnownFmuProblem {report::Severity::kError, std::string(kEsminiScenario),
                                            "esmini has no scenario: its parameters xosc_path and esmini_args are both empty.",
                                            "Set the parameter xosc_path to an OpenSCENARIO file."});
    }
    return problems;
}

bool IsOptionalInputType(const std::string_view message_type) { return message_type == "TrafficUpdate" || message_type == "TrafficCommandUpdate"; }

}  // namespace vecosim::fmi
