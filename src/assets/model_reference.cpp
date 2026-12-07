// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/model_reference.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace vecosim::assets {

namespace {

std::string LowerCaseExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension;
}

bool IsRegularFile(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::filesystem::path Normalized(const std::filesystem::path& path) {
    std::error_code error;
    auto normalized = std::filesystem::weakly_canonical(path, error);
    return error ? path.lexically_normal() : normalized;
}

report::Report Problem(const std::string& model_reference, std::string message, std::string hint) {
    return {report::Severity::kWarning, std::filesystem::u8path(model_reference).filename().u8string(), std::move(message), std::move(hint)};
}

}  // namespace

bool IsAssetModelReference(const std::string& model_reference) { return !model_reference.empty() && LowerCaseExtension(std::filesystem::u8path(model_reference)) == ".xoma"; }

GeometryFileLookup FindGeometryFile(const std::filesystem::path& asset_file) {
    auto gltf_file = asset_file;
    gltf_file.replace_extension(".gltf");
    auto glb_file = asset_file;
    glb_file.replace_extension(".glb");
    const bool has_gltf = IsRegularFile(gltf_file);
    const bool has_glb = IsRegularFile(glb_file);
    GeometryFileLookup lookup;
    lookup.ambiguous = has_gltf && has_glb;
    if (has_gltf) {
        lookup.file = gltf_file;
    } else if (has_glb) {
        lookup.file = glb_file;
    }
    return lookup;
}

ModelReferenceResolution ResolveModelReference(const std::string& model_reference, const std::filesystem::path& base_directory) {
    ModelReferenceResolution resolution;
    if (model_reference.empty()) {
        return resolution;
    }
    const std::string quoted = "\"" + model_reference + "\"";
    if (!IsAssetModelReference(model_reference)) {
        resolution.reports.push_back(Problem(model_reference, "The model reference " + quoted + " is not an OpenMATERIAL 3D asset (.xoma) file.",
                                             "Reference the .xoma file of the asset; its glTF file is found next to it."));
        return resolution;
    }

    const auto reference = std::filesystem::u8path(model_reference);
    if (!reference.is_absolute() && base_directory.empty()) {
        resolution.reports.push_back(Problem(model_reference, "The relative model reference " + quoted + " cannot be resolved: the stream has no folder to resolve it against.",
                                             "Use absolute model references for streams received over TCP."));
        return resolution;
    }
    const auto asset_file = Normalized(reference.is_absolute() ? reference : base_directory / reference);
    if (!IsRegularFile(asset_file)) {
        resolution.reports.push_back(Problem(model_reference, "The model reference " + quoted + " cannot be resolved: " + asset_file.u8string() + " does not exist.",
                                             "Check that the asset exists. Relative references are resolved against the folder of the trace (" + base_directory.u8string() + ")."));
        return resolution;
    }

    const auto geometry = FindGeometryFile(asset_file);
    if (!geometry.file) {
        resolution.reports.push_back(Problem(model_reference, "The asset " + asset_file.u8string() + " has no geometry file.",
                                             "Place a .gltf or .glb file with the same base name next to the .xoma file."));
        return resolution;
    }
    if (geometry.ambiguous) {
        resolution.reports.push_back(Problem(model_reference, "The asset " + asset_file.u8string() + " has both a .gltf and a .glb file; the .gltf file is used.",
                                             "Remove the geometry file that is not needed."));
    }
    resolution.resolved = ResolvedModelReference {asset_file, *geometry.file};
    return resolution;
}

}  // namespace vecosim::assets
