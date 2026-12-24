// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_problems.h"

#include <stdexcept>

#include "assets/open_material_file_loader.h"

namespace vecosim::assets {

namespace {

constexpr const char* kSource = "OpenMATERIAL 3D";

struct ProblemText {
    report::Severity severity;
    std::string introduction;            ///< Introduces the first list of files of a kind.
    std::string follow_up_introduction;  ///< Introduces files found after the first summary.
};

/// The newest OpenMATERIAL 3D version Vecosim knows, whose schema checks files of unknown versions.
std::string NewestVersion() { return std::string(SupportedOpenMaterialVersions().back()); }

ProblemText UnknownVersionText(const char* files) {
    const std::string rules = "; they are used, read with the rules of OpenMATERIAL 3D " + NewestVersion() + ":";
    return {report::Severity::kInfo, ("The following " + std::string(files) + " state an OpenMATERIAL 3D version that Vecosim does not know" + rules),
            ("Further " + std::string(files) + " state an OpenMATERIAL 3D version that Vecosim does not know" + rules)};
}

ProblemText TextOf(const OpenMaterialProblem problem) {
    switch (problem) {
        case OpenMaterialProblem::kInvalidAssetFile:
            return {report::Severity::kError, "The following asset files (.xoma) are invalid; their objects are shown as boxes or extruded base polygons:",
                    "Further asset files (.xoma) are invalid; their objects are shown as boxes or extruded base polygons:"};
        case OpenMaterialProblem::kUnknownAssetVersion:
            return UnknownVersionText("asset files (.xoma)");
        case OpenMaterialProblem::kInvalidMaterialMappingFile:
            return {report::Severity::kWarning, "The following material mapping files (.xomm) are invalid; the materials of their assets count as missing:",
                    "Further material mapping files (.xomm) are invalid; the materials of their assets count as missing:"};
        case OpenMaterialProblem::kUnknownMaterialMappingVersion:
            return UnknownVersionText("material mapping files (.xomm)");
        case OpenMaterialProblem::kInvalidMaterialFile:
            return {report::Severity::kWarning, "The following material files (.xomp) are invalid; their materials count as corrupted:",
                    "Further material files (.xomp) are invalid; their materials count as corrupted:"};
        case OpenMaterialProblem::kUnknownMaterialVersion:
            break;
    }
    return UnknownVersionText("material files (.xomp)");
}

/// The supported OpenMATERIAL 3D versions, e.g. "1.0.0, 1.1.0".
std::string SupportedVersionsText() {
    std::string versions;
    for (const auto version : SupportedOpenMaterialVersions()) {
        versions += (versions.empty() ? "" : ", ") + std::string(version);
    }
    return versions;
}

bool IsUnknownVersion(const OpenMaterialProblem problem) {
    return problem == OpenMaterialProblem::kUnknownAssetVersion || problem == OpenMaterialProblem::kUnknownMaterialMappingVersion ||
           problem == OpenMaterialProblem::kUnknownMaterialVersion;
}

std::string HintOf(const OpenMaterialProblem problem) {
    if (IsUnknownVersion(problem)) {
        return "Vecosim knows OpenMATERIAL 3D " + SupportedVersionsText() + ". It reads what it needs from files of newer versions, but checks them only against the " +
               NewestVersion() + " schema; a newer Vecosim may know their version.";
    }
    return "Check that the files exist, are valid JSON and follow the ASAM OpenMATERIAL 3D schema of their version (Vecosim knows " + SupportedVersionsText() + ").";
}

}  // namespace

std::string UnknownVersionReason(const UnknownVersion& unknown_version) {
    std::string reason = "OpenMATERIAL 3D " + unknown_version.version;
    if (!unknown_version.schema_problems.empty()) {
        reason += "; not valid by the " + NewestVersion() + " schema: " + unknown_version.schema_problems;
    }
    return reason;
}

bool OpenMaterialReportFilter::Allows(const OpenMaterialProblem problem) const {
    switch (problem) {
        case OpenMaterialProblem::kInvalidAssetFile:
        case OpenMaterialProblem::kUnknownAssetVersion:
            return asset_files;
        case OpenMaterialProblem::kInvalidMaterialMappingFile:
        case OpenMaterialProblem::kUnknownMaterialMappingVersion:
            return material_mapping_files;
        case OpenMaterialProblem::kInvalidMaterialFile:
        case OpenMaterialProblem::kUnknownMaterialVersion:
            break;
    }
    return material_files;
}

void OpenMaterialProblemCollector::Add(const OpenMaterialProblem problem, const std::string& file, const std::string& reason) {
    const std::lock_guard lock(mutex_);
    Kind& kind = kinds_.at(static_cast<std::size_t>(problem));
    if (kind.reported.count(file) == 0) {
        kind.pending.try_emplace(file, reason);
    }
}

std::vector<report::Report> OpenMaterialProblemCollector::TakeSummaries(const OpenMaterialReportFilter& filter) {
    std::vector<report::Report> summaries;
    const std::lock_guard lock(mutex_);
    for (std::size_t index = 0; index < kinds_.size(); ++index) {
        Kind& kind = kinds_.at(index);
        const auto problem = static_cast<OpenMaterialProblem>(index);
        if (kind.pending.empty() || !filter.Allows(problem)) {
            continue;  // a kind that is switched off keeps its files until it is switched on again
        }
        summaries.push_back(Summarize(problem, kind.pending, !kind.reported.empty()));
        for (const auto& [file, reason] : kind.pending) {
            kind.reported.insert(file);
        }
        kind.pending.clear();
    }
    return summaries;
}

void OpenMaterialProblemCollector::ForgetReported() {
    const std::lock_guard lock(mutex_);
    for (Kind& kind : kinds_) {
        kind.reported.clear();
    }
}

report::Report OpenMaterialProblemCollector::Summarize(const OpenMaterialProblem problem, const std::map<std::string, std::string>& files, const bool follow_up) {
    if (files.empty()) {
        throw std::invalid_argument("An OpenMATERIAL 3D problem summary needs at least one file.");
    }
    const ProblemText text = TextOf(problem);
    std::string message = follow_up ? text.follow_up_introduction : text.introduction;
    std::size_t listed = 0;
    for (const auto& [file, reason] : files) {
        if (listed == kMaxListedFiles) {
            break;
        }
        message.append("\n- ").append(file).append(": ").append(reason);
        ++listed;
    }
    if (files.size() > listed) {
        message += "\n- ... and " + std::to_string(files.size() - listed) + " more";
    }
    return report::Report {text.severity, kSource, message, HintOf(problem)};
}

}  // namespace vecosim::assets
