// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_MATERIAL_PARAMETERS_H_
#define VECOSIM_RENDER_MODEL_MATERIAL_PARAMETERS_H_

#include <cstdint>

#include <glm/glm.hpp>
#include <tiny_gltf.h>

namespace vecosim::render {

/// glTF alpha mode of a material.
enum class AlphaMode : std::uint8_t {
    kOpaque,  ///< Alpha is ignored.
    kMask,    ///< Fragments below the alpha cutoff are discarded.
    kBlend    ///< Alpha blended (drawn by the transparency pass, not by the solid pass).
};

/**
 * @brief Reference of a material to one texture.
 */
struct MaterialTexture {
    int image_source = -1;                  ///< Index of the glTF image, -1 for none.
    unsigned int coord_set = 0;             ///< Index of the texture coordinate set (TEXCOORD_n).
    glm::mat3 transform = glm::mat3(1.0F);  ///< UV transform from KHR_texture_transform.

    /// @return True if the material references an image.
    [[nodiscard]] bool HasImage() const { return image_source >= 0; }
};

/**
 * @brief All parameters of a glTF PBR material the forward shader uses.
 *
 * Supports the metallic-roughness model (base color, metallic-roughness, emissive, occlusion, normal) and the
 * extensions KHR_texture_transform, KHR_materials_ior, KHR_materials_specular, KHR_materials_clearcoat,
 * KHR_materials_emissive_strength and KHR_materials_unlit. Defaults are the glTF defaults, which are also used for
 * primitives without a material.
 */
struct MaterialParameters {
    glm::vec4 base_color_factor {1.0F};  ///< RGBA base color multiplier (linear).
    MaterialTexture base_color;          ///< Base color texture (sRGB).

    float metallic_factor = 1.0F;        ///< Metalness multiplier.
    float roughness_factor = 1.0F;       ///< Roughness multiplier.
    MaterialTexture metallic_roughness;  ///< Metalness (B) and roughness (G) texture.

    glm::vec3 emissive_factor {0.0F};  ///< Emissive color, already scaled by KHR_materials_emissive_strength.
    MaterialTexture emissive;          ///< Emissive texture (sRGB).

    float occlusion_strength = 1.0F;  ///< Strength of the ambient occlusion.
    MaterialTexture occlusion;        ///< Ambient occlusion texture (R).

    float normal_scale = 1.0F;  ///< Scale of the X/Y components of the tangent-space normal.
    MaterialTexture normal;     ///< Tangent-space normal map.

    float ior = 1.5F;  ///< Index of refraction (KHR_materials_ior).

    float specular_factor = 1.0F;            ///< Specular strength (KHR_materials_specular).
    MaterialTexture specular;                ///< Specular strength texture (A).
    glm::vec3 specular_color_factor {1.0F};  ///< Specular color (KHR_materials_specular).
    MaterialTexture specular_color;          ///< Specular color texture (sRGB).

    float clearcoat_factor = 0.0F;            ///< Clear coat intensity, 0 disables the layer (KHR_materials_clearcoat).
    MaterialTexture clearcoat;                ///< Clear coat intensity texture (R).
    float clearcoat_roughness_factor = 0.0F;  ///< Clear coat roughness.
    MaterialTexture clearcoat_roughness;      ///< Clear coat roughness texture (G).

    bool is_unlit = false;  ///< KHR_materials_unlit: base color without lighting.

    AlphaMode alpha_mode = AlphaMode::kOpaque;  ///< Alpha mode.
    float alpha_cutoff = 0.5F;                  ///< Alpha cutoff of the mask mode.
    bool double_sided = false;                  ///< True to disable back-face culling.
};

/**
 * @brief Extracts the parameters of a material.
 * @param model The model the material belongs to (to resolve texture indices to image sources).
 * @param material The material.
 * @return The parameters. Texture references that cannot be resolved are left empty.
 */
MaterialParameters ExtractMaterialParameters(const tinygltf::Model& model, const tinygltf::Material& material);

/**
 * @brief Resolves a glTF texture index to its image source.
 * @param model The model.
 * @param texture_index Index into the model's textures.
 * @return The image source index, or -1 if the texture index is invalid or the texture has no source.
 */
int ImageSourceOf(const tinygltf::Model& model, int texture_index);

/**
 * @brief Reads the normal texture, its scale, UV set and UV transform.
 * @param parameters Receives the values.
 * @param material The material.
 * @param model The model the material belongs to.
 */
void ProcessNormal(MaterialParameters& parameters, const tinygltf::Material& material, const tinygltf::Model& model);

/**
 * @brief Reads KHR_materials_clearcoat. Ignored for materials that are unlit or use KHR_materials_pbrSpecularGlossiness.
 *
 * clearcoatNormalTexture is not supported; the clear coat layer is shaded with the geometric normal.
 *
 * @param parameters Receives the values.
 * @param material The material.
 * @param model The model the material belongs to.
 */
void ProcessClearcoatExtension(MaterialParameters& parameters, const tinygltf::Material& material, const tinygltf::Model& model);

/**
 * @brief Resolves a glTF textureInfo object stored inside a material extension.
 *
 * Extensions are not parsed by tinygltf, so their textureInfo objects ("index", "texCoord" and a nested
 * KHR_texture_transform) arrive as generic values. Absent properties leave the output untouched; an index that does
 * not reference an image leaves the image source untouched.
 *
 * @param texture_info The textureInfo value.
 * @param model The model the material belongs to.
 * @param texture Receives image source, UV set and UV transform.
 */
void ProcessExtensionTextureInfo(const tinygltf::Value& texture_info, const tinygltf::Model& model, MaterialTexture& texture);

/**
 * @brief Computes the UV transform of the KHR_texture_transform extension (offset, rotation, scale).
 * @param extensions Extensions of a textureInfo.
 * @return The transform, identity without the extension.
 */
glm::mat3 GetUVTransformation(const tinygltf::ExtensionMap& extensions);

/**
 * @param material A material.
 * @return True if it uses KHR_materials_unlit.
 */
bool IsUnlit(const tinygltf::Material& material);

/**
 * @param material A material.
 * @return The emissive strength of KHR_materials_emissive_strength, 1 if absent or the material is unlit.
 */
float GetEmissiveStrength(const tinygltf::Material& material);

/**
 * @param material A material.
 * @return Its alpha mode; unknown modes are opaque.
 */
AlphaMode GetAlphaMode(const tinygltf::Material& material);

/**
 * @param material A material.
 * @return The alpha cutoff of the mask mode; a cutoff of 0 is replaced by the glTF default 0.5.
 */
float GetAlphaCutoff(const tinygltf::Material& material);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_MATERIAL_PARAMETERS_H_
