// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_OPEN_MATERIAL_FILE_LOADER_H_
#define VECOSIM_ASSETS_OPEN_MATERIAL_FILE_LOADER_H_

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "assets/open_material_types.h"

namespace vecosim::assets {

/**
 * @brief Error while loading an ASAM OpenMATERIAL 3D file.
 */
class OpenMaterialError : public std::runtime_error {
   public:
    /**
     * @brief What went wrong.
     */
    enum class Code : std::uint8_t {
        kOpenFailed,     ///< The file does not exist or cannot be read.
        kParseFailed,    ///< The file is not valid JSON.
        kInvalidSchema,  ///< The file violates the schema of the OpenMATERIAL 3D version it states.
        kInvalidVersion  ///< The file states an OpenMATERIAL 3D version Vecosim does not know, and lacks what Vecosim needs to read it.
    };

    /**
     * @brief Creates the error.
     * @param code What went wrong.
     * @param message Description, e.g. the schema violation.
     * @param path The file.
     */
    OpenMaterialError(Code code, const std::string& message, std::filesystem::path path);

    /// @return What went wrong.
    [[nodiscard]] Code ErrorCode() const noexcept { return code_; }

    /// @return The file.
    [[nodiscard]] const std::filesystem::path& Path() const noexcept { return path_; }

   private:
    Code code_;
    std::filesystem::path path_;
};

/// OpenMATERIAL 3D versions whose schemas are embedded, oldest first.
std::vector<std::string_view> SupportedOpenMaterialVersions();

/**
 * @brief Loads and validates an asset (`.xoma`) file.
 *
 * The file is read and parsed once and validated against the asset schema of the OpenMATERIAL 3D version it states.
 * A file that states a version Vecosim does not know (in the form `x.y.z`) is checked against the schema of the
 * newest known version instead; violations do not reject it, but are kept in AssetFile::unknown_version, and the
 * file is read if it has what Vecosim needs (the bounding box).
 *
 * @param path The asset file.
 * @return The asset.
 * @throws OpenMaterialError if the file cannot be read, is not JSON, violates the schema of its known version, or
 * states an unknown version and lacks what Vecosim needs.
 */
AssetFile LoadAssetFile(const std::filesystem::path& path);

/**
 * @brief Loads and validates a material mapping (`.xomm`) file, with versions handled as in LoadAssetFile().
 * @param path The material mapping file.
 * @return The material mapping.
 * @throws OpenMaterialError as LoadAssetFile(); an unknown version needs the mapping table.
 */
MaterialMappingFile LoadMaterialMappingFile(const std::filesystem::path& path);

/**
 * @brief Loads and validates a material (`.xomp`) file, with versions handled as in LoadAssetFile().
 *
 * A material with an unknown version is always used, since its properties stay raw JSON.
 *
 * @param path The material file.
 * @return The material.
 * @throws OpenMaterialError if the file cannot be read, is not JSON or violates the schema of its known version.
 */
MaterialFile LoadMaterialFile(const std::filesystem::path& path);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_OPEN_MATERIAL_FILE_LOADER_H_
