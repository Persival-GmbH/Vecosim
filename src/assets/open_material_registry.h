// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_OPEN_MATERIAL_REGISTRY_H_
#define VECOSIM_ASSETS_OPEN_MATERIAL_REGISTRY_H_

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "assets/file_stamp.h"
#include "assets/gltf_model.h"
#include "assets/open_material_problems.h"
#include "assets/open_material_types.h"

namespace vecosim::assets {

/**
 * @brief Whether a material of a glTF model has an OpenMATERIAL 3D material.
 *
 * The values are the ones the false color shader expects (`is_open_material_exist`).
 */
enum class OpenMaterialExistence : std::uint8_t {
    kMissing = 0,  ///< No material file is mapped to the material.
    kValid = 1,    ///< A material file is mapped and has a UUID.
    kInvalid = 2   ///< A material file is mapped, but it is invalid (or has no UUID).
};

/// ID color of a material without OpenMATERIAL 3D material; the false color shader shows it as missing (red) tiles.
inline constexpr glm::vec3 kMissingOpenMaterialIdColor {1.0F, 0.0F, 0.0F};

/// ID color of a material whose OpenMATERIAL 3D material has no UUID; the false color shader shows it as corrupted
/// (orange) tiles.
inline constexpr glm::vec3 kInvalidOpenMaterialIdColor {0.0F, 1.0F, 0.0F};

/**
 * @brief The OpenMATERIAL 3D material of one material of a glTF model.
 */
struct OpenMaterialAssignment {
    OpenMaterialExistence existence = OpenMaterialExistence::kMissing;  ///< Whether a valid material file is mapped.
    glm::vec3 id_color = kMissingOpenMaterialIdColor;                   ///< Color of the "OpenMATERIAL 3D ID" coloring, see OpenMaterialIdColor().

    /// The material file's validated JSON; an empty object if it is invalid; null if none is mapped. Shared between
    /// all materials with the same UUID.
    std::shared_ptr<const nlohmann::json> material;
};

/**
 * @brief The OpenMATERIAL 3D materials of one glTF model.
 */
struct OpenMaterialAssignments {
    std::vector<OpenMaterialAssignment> materials;  ///< One per glTF material, by material index.

    /// True if the asset has no (valid) material mapping or a material without valid material file, i.e. the
    /// OpenMATERIAL 3D colorings show tiles on it.
    bool incomplete = false;

    /// The material files the materials were read from, each once, whether they exist and are valid or not, with
    /// their stamps from before they were read. Includes the files that supplied a document shared by UUID.
    std::vector<StampedFile> material_files;

    /// True if one of the material files was invalid or of an unknown OpenMATERIAL 3D version, i.e. it was added to
    /// the problem collector.
    bool file_problems = false;
};

/**
 * @brief Extracts a string field from the metadata of a material.
 * @param material The material JSON; absent if no material file is mapped.
 * @param field The metadata field, e.g. "uuid".
 * @return The value, or an empty string if the material is absent or the field is not set.
 */
std::string ExtractMetadataString(const std::optional<nlohmann::json>& material, const std::string& field);

/**
 * @brief Classifies a material as missing, invalid or valid.
 * @param material The material JSON (an empty object for an invalid file); absent if no material file is mapped.
 * @return kMissing without material, kInvalid without UUID, otherwise kValid.
 */
OpenMaterialExistence DetermineExistenceStatus(const std::optional<nlohmann::json>& material);

/**
 * @brief A stable color for a material UUID, from a hash in the style of xxHash.
 *
 * The same UUID gives the same color on every platform; each channel lies in [0, 1).
 *
 * @param material_uuid The UUID.
 * @return The color.
 */
glm::vec3 HashUuidToColor(const std::string& material_uuid);

/**
 * @brief The color of a material in the "OpenMATERIAL 3D ID" coloring.
 * @param material The material JSON (an empty object for an invalid file); absent if no material file is mapped.
 * @return HashUuidToColor() of its UUID, kInvalidOpenMaterialIdColor without UUID, kMissingOpenMaterialIdColor without
 *   material.
 */
glm::vec3 OpenMaterialIdColor(const std::optional<nlohmann::json>& material);

/**
 * @brief Loads the OpenMATERIAL 3D materials of glTF models and shares them.
 *
 * Every material (`.xomp`) file is loaded and validated once, however many models map it. Materials with the same UUID
 * share one JSON document (the first one loaded). Invalid material files and unknown OpenMATERIAL 3D versions are added
 * to the problem collector. Thread-safe: the asset loader's workers share one registry.
 */
class OpenMaterialRegistry {
   public:
    /**
     * @brief Creates the registry.
     * @param problems Receives the problems with material files; must not be null.
     * @param stamp_reader Stamps every material file before it is read (see OpenMaterialAssignments::material_files);
     *   must not be empty.
     */
    explicit OpenMaterialRegistry(std::shared_ptr<OpenMaterialProblemCollector> problems, FileStampReader stamp_reader = ReadFileStamp);

    /**
     * @brief Determines the OpenMATERIAL 3D material of every material of a glTF model.
     *
     * A material is matched by its name against the material mapping (`materialNameOrRgb`); the material file of the
     * matching row is resolved against the mapping file's folder (absolute paths are kept). Without mapping, or without
     * a matching row, the material is missing; if its material file is invalid, it exists but is invalid; a material
     * file of an unknown OpenMATERIAL 3D version is used as valid.
     *
     * @param gltf The glTF model.
     * @param mapping The asset's valid material mapping, or no value if it has none or it is invalid.
     * @param mapping_file The material mapping file; only used with a mapping.
     * @return The materials, one per glTF material; incomplete without mapping or with a material that is not valid.
     */
    OpenMaterialAssignments Resolve(const tinygltf::Model& gltf, const std::optional<MaterialMappingFile>& mapping, const std::filesystem::path& mapping_file);

    /**
     * @brief Forgets all loaded material files, so they are loaded (and their problems collected) again on next use,
     * e.g. when a new session starts. Assignments resolved before keep their materials.
     */
    void Clear();

   private:
    /// A loaded material file.
    struct Material {
        std::shared_ptr<const nlohmann::json> document;  ///< The validated JSON, or an empty object if invalid.
        bool problem = false;                            ///< The file is invalid or of an unknown version.
        std::vector<StampedFile> files;                  ///< The file, and the file that supplied the document if another one.
    };

    /// The first material loaded with a UUID.
    struct SharedDocument {
        std::shared_ptr<const nlohmann::json> document;
        StampedFile source;  ///< The file it was read from.
    };

    Material Load(const std::filesystem::path& file);

    std::shared_ptr<OpenMaterialProblemCollector> problems_;
    FileStampReader stamp_reader_;
    std::mutex mutex_;
    std::unordered_map<std::string, Material> files_;          ///< By normalized path.
    std::unordered_map<std::string, SharedDocument> by_uuid_;  ///< First material of each UUID.
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_OPEN_MATERIAL_REGISTRY_H_
