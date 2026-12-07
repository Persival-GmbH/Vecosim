// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_interface.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <memory>
#include <mutex>
#include <set>
#include <utility>

#include "pugixml.hpp"

#include "fmi/fmu_checks.h"
#include "fmi/load_error.h"
#include "report/reporter.h"

namespace vecosim::fmi {

namespace {

/// Collects the reports of FindOsmpPorts(), which reports through a reporter.
class CollectingSink final : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        const std::lock_guard lock(mutex_);
        reports_.push_back(report);
    }

    std::vector<report::Report> Take() {
        const std::lock_guard lock(mutex_);
        return std::move(reports_);
    }

   private:
    std::mutex mutex_;
    std::vector<report::Report> reports_;
};

std::string Lowercase(const std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](const char character) { return static_cast<char>(std::tolower(static_cast<unsigned char>(character))); });
    return lower;
}

bool EndsWith(const std::string_view text, const std::string_view suffix) { return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix; }

// "scenario.xosc" or "model.tar.gz", but not "1.5" or "v3.": an extension of 1 to 8 letters and digits, the first a letter.
bool HasFileExtension(const std::string_view value) {
    constexpr std::size_t kMaxExtensionLength = 8;
    const std::size_t dot = value.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= value.size() || value.size() - dot - 1 > kMaxExtensionLength) {
        return false;
    }
    const std::string_view extension = value.substr(dot + 1);
    return std::isalpha(static_cast<unsigned char>(extension.front())) != 0 &&
           std::all_of(extension.begin(), extension.end(), [](const char character) { return std::isalnum(static_cast<unsigned char>(character)) != 0; });
}

// Names of the variables that make up the OSMP ports, which are not offered as parameters.
std::set<std::string> PortVariableNames(const ModelDescription& model_description, const std::vector<OsmpPort>& ports) {
    std::set<std::string> names;
    for (const OsmpPort& port : ports) {
        for (const char* suffix : {".base.lo", ".base.hi", ".size"}) {
            names.insert(port.name + suffix);
        }
    }
    for (const Variable& variable : model_description.variables) {
        if (variable.osmp) {
            names.insert(variable.name);
        }
    }
    return names;
}

std::vector<ParameterInfo> Parameters(const ModelDescription& model_description, const std::vector<OsmpPort>& ports) {
    const std::set<std::string> port_variables = PortVariableNames(model_description, ports);
    std::vector<ParameterInfo> parameters;
    for (const Variable& variable : model_description.variables) {
        if (variable.causality != Causality::kParameter || port_variables.count(variable.name) != 0) {
            continue;
        }
        const bool looks_like_path = variable.type == VariableType::kString && LooksLikePathParameter(variable.name, variable.start.value_or(""));
        parameters.push_back(ParameterInfo {variable.name, variable.type, variable.variability, variable.start, variable.description, looks_like_path});
    }
    return parameters;
}

// The interface of an FMI 3.0 FMU: its header and the Error that FMI 3.0 is not supported; nothing else is
// read. No value if the text is not an FMI 3.0 model description.
std::optional<FmuInterface> Fmi3Interface(const std::string& xml, const LoadError& error) {
    pugi::xml_document document;
    if (!document.load_buffer(xml.data(), xml.size())) {
        return std::nullopt;
    }
    const pugi::xml_node root = document.child("fmiModelDescription");
    if (std::string_view(root.attribute("fmiVersion").value()).rfind("3.", 0) != 0) {
        return std::nullopt;
    }
    FmuInterface fmu_interface;
    fmu_interface.fmi_version = FmiVersion::kFmi3;
    fmu_interface.model_name = root.attribute("modelName").value();
    fmu_interface.guid = root.attribute("instantiationToken").value();
    fmu_interface.description = root.attribute("description").value();
    fmu_interface.generation_tool = root.attribute("generationTool").value();
    fmu_interface.model_identifier = root.child("CoSimulation").attribute("modelIdentifier").value();
    fmu_interface.problems.push_back(error.Report());
    return fmu_interface;
}

// Generic relative paths of all entries, folders with a trailing "/".
std::vector<std::string> EntryNames(const FmuZip& zip) {
    std::vector<std::string> names;
    names.reserve(zip.Entries().size());
    for (const FmuZipEntry& entry : zip.Entries()) {
        if (entry.relative_path.empty()) {
            continue;
        }
        names.push_back(entry.relative_path.generic_u8string() + (entry.is_directory ? "/" : ""));
    }
    return names;
}

}  // namespace

FmuInterface ReadFmuInterface(const std::filesystem::path& fmu, const ExtractionLimits& limits) {
    FmuZip zip(fmu, limits);
    const FmuZipEntry* model_description_entry = zip.FindModelDescription();
    if (model_description_entry == nullptr) {
        ThrowLoadError(zip.Source(), "The FMU contains no modelDescription.xml.", "Every FMU has a modelDescription.xml in its root folder; check that the file is an FMU.");
    }
    const std::string xml = zip.ReadEntry(*model_description_entry);
    ModelDescription model_description;
    try {
        model_description = ParseModelDescription(xml, zip.Source());
    } catch (const LoadError& error) {
        if (auto fmi3 = Fmi3Interface(xml, error)) {
            return std::move(*fmi3);
        }
        throw;
    }
    return MakeFmuInterface(model_description, EntryNames(zip), zip.Source());
}

FmuInterface MakeFmuInterface(const ModelDescription& model_description, const std::vector<std::string>& entries, const std::string& source) {
    FmuInterface fmu_interface;
    fmu_interface.fmi_version = model_description.fmi_version;
    fmu_interface.model_name = model_description.model_name;
    fmu_interface.description = model_description.description;
    fmu_interface.generation_tool = model_description.generation_tool;
    fmu_interface.guid = model_description.guid;
    fmu_interface.default_step_size = model_description.default_experiment.step_size;
    if (model_description.co_simulation) {
        fmu_interface.model_identifier = model_description.co_simulation->model_identifier;
        fmu_interface.instantiate_once_per_process = model_description.co_simulation->can_be_instantiated_only_once_per_process;
    }

    report::Reporter reporter;
    const auto port_problems = std::make_shared<CollectingSink>();
    reporter.AddSink(port_problems);
    fmu_interface.ports = FindOsmpPorts(model_description, reporter, source);
    fmu_interface.problems = port_problems->Take();
    for (report::Report& problem : CheckOsmpFmu(model_description, fmu_interface.ports, source)) {
        fmu_interface.problems.push_back(std::move(problem));
    }
    std::optional<report::Report> binary_problem = CheckBinaryEntries(entries, model_description, source);
    fmu_interface.has_binary_for_platform = model_description.co_simulation.has_value() && !binary_problem;
    if (binary_problem) {
        fmu_interface.problems.push_back(std::move(*binary_problem));
    }
    fmu_interface.binary_platforms = BinaryPlatformFolders(entries);
    fmu_interface.osi_version = DeclaredOsiVersion(model_description, fmu_interface.ports);
    fmu_interface.parameters = Parameters(model_description, fmu_interface.ports);
    return fmu_interface;
}

bool LooksLikePathParameter(const std::string_view name, const std::string_view start) {
    static constexpr std::array<std::string_view, 6> kPathWords {"path", "file", "folder", "dir", "directory", "xosc"};
    const std::string lower = Lowercase(name);
    // The word must stand on its own: the whole name, after a separator, or a capitalized camel-case part ("ConfigFile",
    // but not "profile").
    const auto ends_in_word = [&](const std::string_view word) {
        if (!EndsWith(lower, word)) {
            return false;
        }
        const std::size_t begin = name.size() - word.size();
        return begin == 0 || name[begin - 1] == '_' || name[begin - 1] == '-' || name[begin - 1] == '.' || std::isupper(static_cast<unsigned char>(name[begin])) != 0;
    };
    if (std::any_of(kPathWords.begin(), kPathWords.end(), ends_in_word)) {
        return true;
    }
    return start.find_first_of("/\\") != std::string_view::npos || HasFileExtension(start);
}

}  // namespace vecosim::fmi
