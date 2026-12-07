// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_MODEL_REFERENCE_H_
#define VECOSIM_ASSETS_MODEL_REFERENCE_H_

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "report/report.h"

namespace vecosim::assets {

/**
 * @brief Files an OSI `model_reference` points to.
 */
struct ResolvedModelReference {
    std::filesystem::path asset_file;     ///< The OpenMATERIAL 3D asset (`.xoma`) file, absolute and normalized.
    std::filesystem::path geometry_file;  ///< The glTF (`.gltf` or `.glb`) file next to it, absolute and normalized.
};

/**
 * @brief Result of resolving a model reference: the files, if found, and the problems to report.
 */
struct ModelReferenceResolution {
    std::optional<ResolvedModelReference> resolved;  ///< The files; no value if the reference cannot be used.
    std::vector<report::Report> reports;             ///< Problems; may be non-empty also for a resolved reference.
};

/**
 * @brief Result of looking for the geometry file of an asset file.
 */
struct GeometryFileLookup {
    std::optional<std::filesystem::path> file;  ///< The `.gltf` file, otherwise the `.glb` file; no value if neither exists.
    bool ambiguous = false;                     ///< True if both a `.gltf` and a `.glb` file exist.
};

/**
 * @brief Checks whether a model reference names an OpenMATERIAL 3D asset file.
 * @param model_reference The OSI `model_reference`.
 * @return True if it is not empty and has the extension `.xoma` (case-insensitive).
 */
bool IsAssetModelReference(const std::string& model_reference);

/**
 * @brief Finds the geometry of an asset file: the `.gltf` file with the same base name, otherwise the `.glb` file.
 * @param asset_file The asset file; it does not need to exist.
 * @return The geometry file, if any.
 */
GeometryFileLookup FindGeometryFile(const std::filesystem::path& asset_file);

/**
 * @brief Resolves an OSI `model_reference` to its asset and geometry files.
 *
 * A relative reference is resolved against @p base_directory (the trace folder in trace playback), an absolute one is
 * used as is. An empty reference resolves to nothing without a report, since objects without a model are valid OSI.
 * Problems are returned as reports with the reference's file name as source and no frame-specific data, so that the
 * reporter's deduplication collapses repeats: Warning for a reference that is not a `.xoma` file, does not
 * exist or has no geometry file, and Warning if both a `.gltf` and a `.glb` file exist (the `.gltf` file is used).
 * Only touches the file system; thread-safe.
 *
 * @param model_reference The OSI `model_reference` (UTF-8).
 * @param base_directory Folder relative references are resolved against; empty if there is none (TCP streams), then
 * relative references are reported as unresolvable.
 * @return The resolution.
 */
ModelReferenceResolution ResolveModelReference(const std::string& model_reference, const std::filesystem::path& base_directory);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_MODEL_REFERENCE_H_
