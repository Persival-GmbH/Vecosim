// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_FALSE_COLOR_H_
#define VECOSIM_RENDER_FALSE_COLOR_H_

#include <cstdint>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief False color modes of the solid pass, which color the scene by mesh attributes instead of shading it.
 */
enum class FalseColorMode : std::uint8_t {
    kOff,                    ///< Regular shading.
    kPrimitiveId,            ///< A color per triangle (gl_PrimitiveID).
    kGeometryId,             ///< A color per glTF mesh.
    kMaterialId,             ///< A color per glTF material.
    kOpenMaterialExistence,  ///< Green where an OpenMATERIAL 3D material exists; tiles where it is missing or corrupted.
    kOpenMaterialId          ///< A color per OpenMATERIAL 3D material UUID; tiles where it is missing or corrupted.
};

/**
 * @brief Which coloring the false color shader applies (its `color_by_*` switches).
 */
struct FalseColorSwitches {
    bool primitive_id = false;             ///< color_by_primitive_id.
    bool geometry_id = false;              ///< color_by_geometry_id.
    bool material_id = false;              ///< color_by_material_id.
    bool open_material_existence = false;  ///< color_by_open_material_existence.
    bool open_material_id = false;         ///< color_by_open_material_id.
};

/**
 * @param mode A false color mode.
 * @return The shader switches of the mode; all off for kOff.
 */
FalseColorSwitches SwitchesOf(FalseColorMode mode);

/**
 * @brief The OpenMATERIAL 3D information of one glTF material, as the false color shader takes it.
 */
struct MaterialFalseColor {
    /// 0: no OpenMATERIAL 3D material (missing tiles), 1: valid material, 2: invalid material (corrupted tiles).
    int open_material_existence = 0;
    /// Color of the "OpenMATERIAL 3D ID" mode; (1, 0, 0) and (0, 1, 0) are the shader's markers for missing and invalid
    /// materials (drawn as tiles).
    glm::vec3 open_material_id_color {1.0F, 0.0F, 0.0F};
};

/**
 * @brief The false color data of one model.
 */
struct ModelFalseColors {
    int id_offset = 0;                          ///< Added to geometry and material ids, see FalseColorIdOffset().
    std::vector<MaterialFalseColor> materials;  ///< By glTF material index.

    /**
     * @param material A glTF material index; -1 for primitives without material.
     * @return Its OpenMATERIAL 3D information; a missing material for indices without entry.
     */
    [[nodiscard]] MaterialFalseColor For(int material) const;
};

/**
 * @brief The offset that makes the geometry and material ids of different models differ, from the model's identity.
 *
 * The 32-bit FNV-1a hash of the key modulo 1000, so that it is the same on every platform and compiler (unlike
 * std::hash).
 *
 * @param model_key Identity of the model, e.g. the path of its asset file; empty for generated geometry.
 * @return A value from 0 to 999.
 */
int FalseColorIdOffset(std::string_view model_key);

/**
 * @param mesh glTF mesh index.
 * @param id_offset The model's offset.
 * @return The `geometry_id` of the mesh's primitives.
 */
int GeometryId(int mesh, int id_offset);

/**
 * @param material glTF material index; -1 for primitives without material.
 * @param id_offset The model's offset.
 * @return The `material_id` of the material's primitives.
 */
int MaterialId(int material, int id_offset);

/// Edge length in pixels of the tile textures of missing and corrupted OpenMATERIAL 3D materials.
inline constexpr int kOpenMaterialTileTextureSize = 56;

/**
 * @brief A 2x2 checker image: the top left and bottom right quarters in the first color, the others in the second.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param first_color First color (RGB, 0 to 1).
 * @param second_color Second color (RGB, 0 to 1).
 * @return Tightly packed RGB8 pixels, row by row.
 */
std::vector<std::uint8_t> TwoColorCheckerImage(int width, int height, const glm::vec3& first_color, const glm::vec3& second_color);

/// Axis of the views that place the tiles of missing and corrupted materials on the surfaces.
enum class TileAxis : std::uint8_t {
    kPositiveX,  ///< Surfaces facing x.
    kPositiveY,  ///< Surfaces facing y.
    kPositiveZ   ///< Surfaces facing z.
};

/**
 * @brief The view matrix that projects the tile texture onto surfaces facing an axis (`camera_positive_x/y/z`).
 * @param axis The axis.
 * @return A look-at matrix from the unit point on the axis to the origin.
 */
glm::mat4 TileViewMatrix(TileAxis axis);

/**
 * @brief Sets the per-frame false color uniforms of a forward program: the switches of the mode and the tile views.
 * Requires the program to be current.
 * @param uniforms Uniform locations of the program.
 * @param mode The mode of the frame.
 */
void ApplyFalseColorMode(const ProgramUniforms& uniforms, FalseColorMode mode);

/**
 * @brief Sets the per-primitive false color uniforms. Requires the program to be current.
 * @param uniforms Uniform locations of the program.
 * @param geometry_id See GeometryId().
 * @param material_id See MaterialId().
 * @param material OpenMATERIAL 3D information of the primitive's material.
 */
void UploadFalseColorIds(const ProgramUniforms& uniforms, int geometry_id, int material_id, const MaterialFalseColor& material);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_FALSE_COLOR_H_
