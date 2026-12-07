// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/material_parameters.h"

#include <cstddef>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

namespace vecosim::render {

namespace {

constexpr const char* kUnlitExtension = "KHR_materials_unlit";
constexpr const char* kSpecularGlossinessExtension = "KHR_materials_pbrSpecularGlossiness";
constexpr float kDefaultAlphaCutoff = 0.5F;

bool HasExtension(const tinygltf::Material& material, const char* name) { return material.extensions.find(name) != material.extensions.end(); }

/// Material extensions that must be ignored on unlit and specular-glossiness materials.
bool AcceptsPbrExtensions(const tinygltf::Material& material) { return !HasExtension(material, kSpecularGlossinessExtension) && !HasExtension(material, kUnlitExtension); }

float ReadNumber(const tinygltf::Value& value, const float fallback) { return value.IsNumber() ? static_cast<float>(value.GetNumberAsDouble()) : fallback; }

/// Reads element @p index of a numeric array value, or the fallback.
float ReadArrayNumber(const tinygltf::Value& value, const std::size_t index, const float fallback) {
    if (!value.IsArray() || index >= value.ArrayLen()) {
        return fallback;
    }
    return ReadNumber(value.Get(index), fallback);
}

MaterialTexture ReadTextureInfo(const tinygltf::Model& model, const int index, const int tex_coord, const tinygltf::ExtensionMap& extensions) {
    MaterialTexture texture;
    texture.image_source = ImageSourceOf(model, index);
    texture.coord_set = tex_coord > 0 ? static_cast<unsigned int>(tex_coord) : 0U;
    texture.transform = GetUVTransformation(extensions);
    return texture;
}

void ProcessBaseColor(MaterialParameters& parameters, const tinygltf::Model& model, const tinygltf::PbrMetallicRoughness& pbr) {
    if (pbr.baseColorFactor.size() >= 4) {
        parameters.base_color_factor = glm::vec4(static_cast<float>(pbr.baseColorFactor[0]), static_cast<float>(pbr.baseColorFactor[1]), static_cast<float>(pbr.baseColorFactor[2]),
                                                 static_cast<float>(pbr.baseColorFactor[3]));
    }
    parameters.base_color = ReadTextureInfo(model, pbr.baseColorTexture.index, pbr.baseColorTexture.texCoord, pbr.baseColorTexture.extensions);
}

void ProcessMetallicRoughness(MaterialParameters& parameters, const tinygltf::Model& model, const tinygltf::PbrMetallicRoughness& pbr) {
    parameters.metallic_factor = static_cast<float>(pbr.metallicFactor);
    parameters.roughness_factor = static_cast<float>(pbr.roughnessFactor);
    parameters.metallic_roughness = ReadTextureInfo(model, pbr.metallicRoughnessTexture.index, pbr.metallicRoughnessTexture.texCoord, pbr.metallicRoughnessTexture.extensions);
}

void ProcessEmissive(MaterialParameters& parameters, const tinygltf::Model& model, const tinygltf::Material& material) {
    if (material.emissiveFactor.size() >= 3) {
        parameters.emissive_factor =
            glm::vec3(static_cast<float>(material.emissiveFactor[0]), static_cast<float>(material.emissiveFactor[1]), static_cast<float>(material.emissiveFactor[2]));
    }
    parameters.emissive_factor *= GetEmissiveStrength(material);
    parameters.emissive = ReadTextureInfo(model, material.emissiveTexture.index, material.emissiveTexture.texCoord, material.emissiveTexture.extensions);
}

void ProcessOcclusion(MaterialParameters& parameters, const tinygltf::Model& model, const tinygltf::Material& material) {
    parameters.occlusion_strength = static_cast<float>(material.occlusionTexture.strength);
    parameters.occlusion = ReadTextureInfo(model, material.occlusionTexture.index, material.occlusionTexture.texCoord, material.occlusionTexture.extensions);
}

void ProcessIorExtension(MaterialParameters& parameters, const tinygltf::Material& material) {
    const auto extension = material.extensions.find("KHR_materials_ior");
    if (extension == material.extensions.end() || !AcceptsPbrExtensions(material)) {
        return;
    }
    if (extension->second.Has("ior")) {
        parameters.ior = ReadNumber(extension->second.Get("ior"), parameters.ior);
    }
}

void ProcessSpecularExtension(MaterialParameters& parameters, const tinygltf::Material& material, const tinygltf::Model& model) {
    const auto extension = material.extensions.find("KHR_materials_specular");
    if (extension == material.extensions.end() || !AcceptsPbrExtensions(material)) {
        return;
    }
    const auto& specular = extension->second;
    if (specular.Has("specularFactor")) {
        parameters.specular_factor = ReadNumber(specular.Get("specularFactor"), parameters.specular_factor);
    }
    if (specular.Has("specularColorFactor")) {
        const auto& color = specular.Get("specularColorFactor");
        parameters.specular_color_factor = glm::vec3(ReadArrayNumber(color, 0, 1.0F), ReadArrayNumber(color, 1, 1.0F), ReadArrayNumber(color, 2, 1.0F));
    }
    if (specular.Has("specularTexture")) {
        ProcessExtensionTextureInfo(specular.Get("specularTexture"), model, parameters.specular);
    }
    if (specular.Has("specularColorTexture")) {
        ProcessExtensionTextureInfo(specular.Get("specularColorTexture"), model, parameters.specular_color);
    }
}

}  // namespace

int ImageSourceOf(const tinygltf::Model& model, const int texture_index) {
    if (texture_index < 0 || static_cast<std::size_t>(texture_index) >= model.textures.size()) {
        return -1;
    }
    const int source = model.textures[static_cast<std::size_t>(texture_index)].source;
    return source >= 0 ? source : -1;
}

MaterialParameters ExtractMaterialParameters(const tinygltf::Model& model, const tinygltf::Material& material) {
    MaterialParameters parameters;
    ProcessBaseColor(parameters, model, material.pbrMetallicRoughness);
    ProcessMetallicRoughness(parameters, model, material.pbrMetallicRoughness);
    ProcessEmissive(parameters, model, material);
    ProcessOcclusion(parameters, model, material);
    ProcessNormal(parameters, material, model);
    ProcessIorExtension(parameters, material);
    ProcessSpecularExtension(parameters, material, model);
    ProcessClearcoatExtension(parameters, material, model);
    parameters.is_unlit = IsUnlit(material);
    parameters.alpha_mode = GetAlphaMode(material);
    parameters.alpha_cutoff = GetAlphaCutoff(material);
    parameters.double_sided = material.doubleSided;
    return parameters;
}

void ProcessNormal(MaterialParameters& parameters, const tinygltf::Material& material, const tinygltf::Model& model) {
    parameters.normal_scale = static_cast<float>(material.normalTexture.scale);
    parameters.normal = ReadTextureInfo(model, material.normalTexture.index, material.normalTexture.texCoord, material.normalTexture.extensions);
}

void ProcessClearcoatExtension(MaterialParameters& parameters, const tinygltf::Material& material, const tinygltf::Model& model) {
    const auto extension = material.extensions.find("KHR_materials_clearcoat");
    if (extension == material.extensions.end() || !AcceptsPbrExtensions(material)) {
        return;
    }
    const auto& clearcoat = extension->second;
    if (clearcoat.Has("clearcoatFactor")) {
        parameters.clearcoat_factor = ReadNumber(clearcoat.Get("clearcoatFactor"), parameters.clearcoat_factor);
    }
    if (clearcoat.Has("clearcoatRoughnessFactor")) {
        parameters.clearcoat_roughness_factor = ReadNumber(clearcoat.Get("clearcoatRoughnessFactor"), parameters.clearcoat_roughness_factor);
    }
    if (clearcoat.Has("clearcoatTexture")) {
        ProcessExtensionTextureInfo(clearcoat.Get("clearcoatTexture"), model, parameters.clearcoat);
    }
    if (clearcoat.Has("clearcoatRoughnessTexture")) {
        ProcessExtensionTextureInfo(clearcoat.Get("clearcoatRoughnessTexture"), model, parameters.clearcoat_roughness);
    }
}

void ProcessExtensionTextureInfo(const tinygltf::Value& texture_info, const tinygltf::Model& model, MaterialTexture& texture) {
    if (texture_info.Has("index") && texture_info.Get("index").IsInt()) {
        if (const int source = ImageSourceOf(model, texture_info.Get("index").GetNumberAsInt()); source >= 0) {
            texture.image_source = source;
        }
    }
    if (texture_info.Has("texCoord") && texture_info.Get("texCoord").IsInt()) {
        const int coord_set = texture_info.Get("texCoord").GetNumberAsInt();
        texture.coord_set = coord_set > 0 ? static_cast<unsigned int>(coord_set) : 0U;
    }
    if (texture_info.Has("extensions") && texture_info.Get("extensions").IsObject()) {
        tinygltf::ExtensionMap extensions;
        for (const auto& [name, value] : texture_info.Get("extensions").Get<tinygltf::Value::Object>()) {
            extensions.emplace(name, value);
        }
        texture.transform = GetUVTransformation(extensions);
    }
}

glm::mat3 GetUVTransformation(const tinygltf::ExtensionMap& extensions) {
    const auto extension = extensions.find("KHR_texture_transform");
    if (extension == extensions.end()) {
        return glm::identity<glm::mat3>();
    }
    const auto& texture_transform = extension->second;
    glm::vec2 offset(0.0F);
    glm::vec2 scale(1.0F);
    float rotation = 0.0F;
    if (texture_transform.Has("offset")) {
        const auto& value = texture_transform.Get("offset");
        offset = glm::vec2(ReadArrayNumber(value, 0, 0.0F), ReadArrayNumber(value, 1, 0.0F));
    }
    if (texture_transform.Has("scale")) {
        const auto& value = texture_transform.Get("scale");
        scale = glm::vec2(ReadArrayNumber(value, 0, 1.0F), ReadArrayNumber(value, 1, 1.0F));
    }
    if (texture_transform.Has("rotation")) {
        rotation = ReadNumber(texture_transform.Get("rotation"), 0.0F);
    }
    // Column-major: translation * rotation * scale, as defined by the extension.
    const glm::mat3 translation_matrix({1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {offset.x, offset.y, 1.0F});
    const glm::mat3 scale_matrix({scale.x, 0.0F, 0.0F}, {0.0F, scale.y, 0.0F}, {0.0F, 0.0F, 1.0F});
    const glm::mat3 rotation_matrix({glm::cos(rotation), -glm::sin(rotation), 0.0F}, {glm::sin(rotation), glm::cos(rotation), 0.0F}, {0.0F, 0.0F, 1.0F});
    return translation_matrix * rotation_matrix * scale_matrix;
}

bool IsUnlit(const tinygltf::Material& material) { return HasExtension(material, kUnlitExtension); }

float GetEmissiveStrength(const tinygltf::Material& material) {
    // The strength scales the emissive factor, so emission can exceed the [0, 1] range, e.g. for lights. The
    // extension must not be used together with KHR_materials_unlit.
    const auto extension = material.extensions.find("KHR_materials_emissive_strength");
    if (extension == material.extensions.end() || IsUnlit(material) || !extension->second.Has("emissiveStrength")) {
        return 1.0F;
    }
    return ReadNumber(extension->second.Get("emissiveStrength"), 1.0F);
}

AlphaMode GetAlphaMode(const tinygltf::Material& material) {
    if (material.alphaMode == "MASK") {
        return AlphaMode::kMask;
    }
    if (material.alphaMode == "BLEND") {
        return AlphaMode::kBlend;
    }
    return AlphaMode::kOpaque;
}

float GetAlphaCutoff(const tinygltf::Material& material) { return material.alphaCutoff != 0.0 ? static_cast<float>(material.alphaCutoff) : kDefaultAlphaCutoff; }

}  // namespace vecosim::render
