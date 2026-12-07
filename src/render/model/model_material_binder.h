// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_MODEL_MATERIAL_BINDER_H_
#define VECOSIM_RENDER_MODEL_MODEL_MATERIAL_BINDER_H_

#include <functional>
#include <vector>

#include <glad/glad.h>
#include <tiny_gltf.h>

#include "render/model/material_parameters.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief Neutral 1x1 textures used where a material has no texture or its texture is not uploaded (yet).
 */
struct FallbackTextures {
    GLuint white = 0;  ///< Opaque white; neutral for multiplied textures.
    GLuint black = 0;  ///< Opaque black; neutral for the emissive texture.
};

/**
 * @brief The texture names to bind for one material.
 */
struct MaterialTextureNames {
    GLuint base_color = 0;            ///< Base color.
    GLuint metallic_roughness = 0;    ///< Metallic-roughness.
    GLuint emissive = 0;              ///< Emissive.
    GLuint occlusion = 0;             ///< Ambient occlusion.
    GLuint normal = 0;                ///< Normal map.
    bool has_normal_texture = false;  ///< True if a real normal map is bound (the fallback must not perturb normals).
    GLuint specular = 0;              ///< Specular strength.
    GLuint specular_color = 0;        ///< Specular color.
    GLuint clearcoat = 0;             ///< Clear coat intensity.
    GLuint clearcoat_roughness = 0;   ///< Clear coat roughness.
};

/// Returns the uploaded texture of a glTF image source, or 0 if there is none (yet).
using ImageTextureLookup = std::function<GLuint(int image_source)>;

/**
 * @brief Chooses the texture names of a material.
 *
 * Missing or not yet uploaded textures are replaced by the white fallback, except for the emissive texture, which is
 * replaced by the black one so that a model does not glow while its textures are still streaming in, and the normal
 * map, which is switched off.
 *
 * @param parameters The material.
 * @param lookup Uploaded textures by image source.
 * @param fallbacks The fallback textures.
 * @return The names to bind.
 */
MaterialTextureNames ResolveMaterialTextures(const MaterialParameters& parameters, const ImageTextureLookup& lookup, const FallbackTextures& fallbacks);

/**
 * @brief Uploads glTF PBR materials to the forward shading program.
 *
 * The material parameters are extracted once at construction, so drawing only binds them. Texture names are resolved
 * on every bind, so textures uploaded later (see MultipleModelsTexturesLoader) appear as soon as they are available.
 */
class ModelMaterialBinder {
   public:
    /**
     * @brief Extracts the parameters of all materials of a model.
     * @param model The model.
     */
    explicit ModelMaterialBinder(const tinygltf::Model& model);

    /**
     * @param material_index Index of a material, negative for "no material".
     * @return Its parameters; the glTF default material for invalid indices.
     */
    [[nodiscard]] const MaterialParameters& Parameters(int material_index) const;

    /// @return Number of materials.
    [[nodiscard]] std::size_t MaterialCount() const { return materials_.size(); }

    /**
     * @brief Uploads a material: uniforms and texture bindings on the units of TextureUnit. Requires the program to
     * be current.
     * @param parameters The material.
     * @param uniforms Uniform locations of the current program.
     * @param lookup Uploaded textures by image source.
     * @param fallbacks The fallback textures.
     */
    static void Bind(const MaterialParameters& parameters, const ProgramUniforms& uniforms, const ImageTextureLookup& lookup, const FallbackTextures& fallbacks);

   private:
    std::vector<MaterialParameters> materials_;
    MaterialParameters default_material_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_MODEL_MATERIAL_BINDER_H_
