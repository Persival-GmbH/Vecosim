// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/model_material_binder.h"

#include <cstddef>

#include <glm/gtc/type_ptr.hpp>

#include "render/texture_units.h"

namespace vecosim::render {

namespace {

GLuint Resolve(const MaterialTexture& texture, const ImageTextureLookup& lookup, const GLuint fallback) {
    if (!texture.HasImage() || !lookup) {
        return fallback;
    }
    const GLuint name = lookup(texture.image_source);
    return name != 0 ? name : fallback;
}

void BindTexture(const GLint unit, const GLuint texture) {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(GL_TEXTURE_2D, texture);
}

void UploadTextureTransform(const GLint coord_set_location, const GLint transform_location, const MaterialTexture& texture) {
    glUniform1ui(coord_set_location, texture.coord_set);
    glUniformMatrix3fv(transform_location, 1, GL_FALSE, glm::value_ptr(texture.transform));
}

}  // namespace

MaterialTextureNames ResolveMaterialTextures(const MaterialParameters& parameters, const ImageTextureLookup& lookup, const FallbackTextures& fallbacks) {
    MaterialTextureNames names;
    names.base_color = Resolve(parameters.base_color, lookup, fallbacks.white);
    names.metallic_roughness = Resolve(parameters.metallic_roughness, lookup, fallbacks.white);
    names.emissive = Resolve(parameters.emissive, lookup, parameters.emissive.HasImage() ? fallbacks.black : fallbacks.white);
    names.occlusion = Resolve(parameters.occlusion, lookup, fallbacks.white);
    names.normal = Resolve(parameters.normal, lookup, fallbacks.white);
    names.has_normal_texture = parameters.normal.HasImage() && lookup && lookup(parameters.normal.image_source) != 0;
    names.specular = Resolve(parameters.specular, lookup, fallbacks.white);
    names.specular_color = Resolve(parameters.specular_color, lookup, fallbacks.white);
    names.clearcoat = Resolve(parameters.clearcoat, lookup, fallbacks.white);
    names.clearcoat_roughness = Resolve(parameters.clearcoat_roughness, lookup, fallbacks.white);
    return names;
}

ModelMaterialBinder::ModelMaterialBinder(const tinygltf::Model& model) {
    materials_.reserve(model.materials.size());
    for (const auto& material : model.materials) {
        materials_.push_back(ExtractMaterialParameters(model, material));
    }
}

const MaterialParameters& ModelMaterialBinder::Parameters(const int material_index) const {
    if (material_index < 0 || static_cast<std::size_t>(material_index) >= materials_.size()) {
        return default_material_;
    }
    return materials_[static_cast<std::size_t>(material_index)];
}

void ModelMaterialBinder::Bind(const MaterialParameters& parameters, const ProgramUniforms& uniforms, const ImageTextureLookup& lookup, const FallbackTextures& fallbacks) {
    const MaterialTextureNames names = ResolveMaterialTextures(parameters, lookup, fallbacks);

    // Base color
    glUniform4fv(uniforms.u_base_color_factor, 1, glm::value_ptr(parameters.base_color_factor));
    UploadTextureTransform(uniforms.color_texture_coord_set, uniforms.base_color_texture_transform, parameters.base_color);
    BindTexture(TextureUnit::kBaseColor, names.base_color);

    // Metallic-roughness
    glUniform1f(uniforms.u_metallic_factor, parameters.metallic_factor);
    glUniform1f(uniforms.u_roughness_factor, parameters.roughness_factor);
    UploadTextureTransform(uniforms.metallic_roughness_texture_coord_set, uniforms.metallic_roughness_texture_transform, parameters.metallic_roughness);
    BindTexture(TextureUnit::kMetallicRoughness, names.metallic_roughness);

    // Emissive
    glUniform3fv(uniforms.u_emissive_factor, 1, glm::value_ptr(parameters.emissive_factor));
    UploadTextureTransform(uniforms.emissive_texture_coord_set, uniforms.emissive_texture_transform, parameters.emissive);
    BindTexture(TextureUnit::kEmissive, names.emissive);

    // Occlusion
    glUniform1f(uniforms.u_occlusion_strength, parameters.occlusion_strength);
    UploadTextureTransform(uniforms.occlusion_texture_coord_set, uniforms.occlusion_texture_transform, parameters.occlusion);
    BindTexture(TextureUnit::kOcclusion, names.occlusion);

    // Normal
    glUniform1f(uniforms.u_normal_scale, parameters.normal_scale);
    glUniform1i(uniforms.u_has_normal_texture, names.has_normal_texture ? 1 : 0);
    UploadTextureTransform(uniforms.normal_texture_coord_set, uniforms.normal_texture_transform, parameters.normal);
    BindTexture(TextureUnit::kNormal, names.normal);

    // KHR_materials_ior
    glUniform1f(uniforms.khr_material_ior, parameters.ior);

    // KHR_materials_specular
    glUniform1f(uniforms.specular_factor, parameters.specular_factor);
    glUniform3fv(uniforms.specular_color_factor, 1, glm::value_ptr(parameters.specular_color_factor));
    UploadTextureTransform(uniforms.specular_coord_set, uniforms.specular_texture_transform, parameters.specular);
    UploadTextureTransform(uniforms.specular_color_coord_set, uniforms.specular_color_texture_transform, parameters.specular_color);
    BindTexture(TextureUnit::kSpecular, names.specular);
    BindTexture(TextureUnit::kSpecularColor, names.specular_color);

    // KHR_materials_clearcoat
    glUniform1f(uniforms.clearcoat_factor, parameters.clearcoat_factor);
    glUniform1f(uniforms.clearcoat_roughness_factor, parameters.clearcoat_roughness_factor);
    UploadTextureTransform(uniforms.clearcoat_coord_set, uniforms.clearcoat_texture_transform, parameters.clearcoat);
    UploadTextureTransform(uniforms.clearcoat_roughness_coord_set, uniforms.clearcoat_roughness_texture_transform, parameters.clearcoat_roughness);
    BindTexture(TextureUnit::kClearcoat, names.clearcoat);
    BindTexture(TextureUnit::kClearcoatRoughness, names.clearcoat_roughness);

    // KHR_materials_unlit
    glUniform1i(uniforms.is_unlit, parameters.is_unlit ? 1 : 0);

    // Alpha mode: the solid pass discards masked fragments below the cutoff; 0 means opaque.
    constexpr GLint kShaderAlphaModeOpaque = 0;
    constexpr GLint kShaderAlphaModeMask = 2;
    glUniform1i(uniforms.alpha_mode, parameters.alpha_mode == AlphaMode::kMask ? kShaderAlphaModeMask : kShaderAlphaModeOpaque);
    glUniform1f(uniforms.alpha_cut_of, parameters.alpha_cutoff);
}

}  // namespace vecosim::render
