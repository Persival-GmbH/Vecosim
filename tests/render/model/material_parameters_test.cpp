// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/material_parameters.h"

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr int kImageSource = 3;

/// Builds a model with a single texture (index 0) pointing at image source kImageSource.
tinygltf::Model MakeModelWithOneTexture() {
    tinygltf::Model model;
    tinygltf::Texture texture;
    texture.source = kImageSource;
    model.textures.push_back(texture);
    return model;
}

/// Builds a glTF textureInfo value as it appears inside a material extension.
tinygltf::Value MakeExtensionTextureInfo(const int index, const int tex_coord) {
    tinygltf::Value::Object texture_info;
    texture_info["index"] = tinygltf::Value(index);
    texture_info["texCoord"] = tinygltf::Value(tex_coord);
    return tinygltf::Value(texture_info);
}

tinygltf::Value MakeOffsetTransform(const double x, const double y) {
    tinygltf::Value::Array offset;
    offset.emplace_back(x);
    offset.emplace_back(y);
    tinygltf::Value::Object transform;
    transform["offset"] = tinygltf::Value(offset);
    return tinygltf::Value(transform);
}

// A material without a normal texture keeps the presence flag off, so the shader keeps the geometric normal.
TEST(MaterialParametersNormalTest, MaterialWithoutNormalTextureHasNoImage) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    const tinygltf::Material material;  // normalTexture.index defaults to -1
    MaterialParameters parameters;

    ProcessNormal(parameters, material, model);

    EXPECT_FALSE(parameters.normal.HasImage());
    EXPECT_FLOAT_EQ(parameters.normal_scale, 1.0F) << "glTF default normalTexture.scale is 1.0";
    EXPECT_EQ(parameters.normal.coord_set, 0U);
    EXPECT_EQ(parameters.normal.transform, glm::mat3(1.0F));
}

TEST(MaterialParametersNormalTest, MaterialWithNormalTextureResolvesItsImageSource) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    material.normalTexture.index = 0;
    MaterialParameters parameters;

    ProcessNormal(parameters, material, model);

    EXPECT_TRUE(parameters.normal.HasImage());
    EXPECT_EQ(parameters.normal.image_source, kImageSource);
}

TEST(MaterialParametersNormalTest, ScaleAndTexCoordSetArePropagated) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    material.normalTexture.index = 0;
    material.normalTexture.scale = 0.75;
    material.normalTexture.texCoord = 1;
    MaterialParameters parameters;

    ProcessNormal(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.normal_scale, 0.75F);
    EXPECT_EQ(parameters.normal.coord_set, 1U);
}

TEST(MaterialParametersNormalTest, TextureWithoutImageSourceHasNoImage) {
    tinygltf::Model model;
    tinygltf::Texture texture;
    texture.source = -1;
    model.textures.push_back(texture);
    tinygltf::Material material;
    material.normalTexture.index = 0;
    MaterialParameters parameters;

    ProcessNormal(parameters, material, model);

    EXPECT_FALSE(parameters.normal.HasImage());
}

TEST(MaterialParametersNormalTest, TextureTransformOffsetIsApplied) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    material.normalTexture.index = 0;
    material.normalTexture.extensions["KHR_texture_transform"] = MakeOffsetTransform(0.5, 0.25);
    MaterialParameters parameters;

    ProcessNormal(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.normal.transform[2][0], 0.5F);
    EXPECT_FLOAT_EQ(parameters.normal.transform[2][1], 0.25F);
}

TEST(MaterialParametersClearcoatTest, MaterialWithoutExtensionDisablesClearcoat) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    const tinygltf::Material material;
    MaterialParameters parameters;

    ProcessClearcoatExtension(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.clearcoat_factor, 0.0F);
    EXPECT_FLOAT_EQ(parameters.clearcoat_roughness_factor, 0.0F);
    EXPECT_FALSE(parameters.clearcoat.HasImage());
    EXPECT_FALSE(parameters.clearcoat_roughness.HasImage());
}

// The factors of a car paint like clear coat (as exported by Blender) must be propagated.
TEST(MaterialParametersClearcoatTest, FactorsArePropagated) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    tinygltf::Value::Object clearcoat;
    clearcoat["clearcoatFactor"] = tinygltf::Value(0.8);
    clearcoat["clearcoatRoughnessFactor"] = tinygltf::Value(0.15);
    material.extensions["KHR_materials_clearcoat"] = tinygltf::Value(clearcoat);
    MaterialParameters parameters;

    ProcessClearcoatExtension(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.clearcoat_factor, 0.8F);
    EXPECT_FLOAT_EQ(parameters.clearcoat_roughness_factor, 0.15F);
    EXPECT_FALSE(parameters.clearcoat.HasImage());
}

TEST(MaterialParametersClearcoatTest, TexturesAreResolved) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    tinygltf::Value::Object clearcoat;
    clearcoat["clearcoatFactor"] = tinygltf::Value(1.0);
    clearcoat["clearcoatTexture"] = MakeExtensionTextureInfo(0, 1);
    tinygltf::Value::Object texture_extensions;
    texture_extensions["KHR_texture_transform"] = MakeOffsetTransform(0.5, 0.25);
    tinygltf::Value::Object roughness_texture = MakeExtensionTextureInfo(0, 0).Get<tinygltf::Value::Object>();
    roughness_texture["extensions"] = tinygltf::Value(texture_extensions);
    clearcoat["clearcoatRoughnessTexture"] = tinygltf::Value(roughness_texture);
    material.extensions["KHR_materials_clearcoat"] = tinygltf::Value(clearcoat);
    MaterialParameters parameters;

    ProcessClearcoatExtension(parameters, material, model);

    EXPECT_EQ(parameters.clearcoat.image_source, kImageSource);
    EXPECT_EQ(parameters.clearcoat.coord_set, 1U);
    EXPECT_EQ(parameters.clearcoat.transform, glm::mat3(1.0F));
    EXPECT_EQ(parameters.clearcoat_roughness.image_source, kImageSource);
    EXPECT_EQ(parameters.clearcoat_roughness.coord_set, 0U);
    EXPECT_FLOAT_EQ(parameters.clearcoat_roughness.transform[2][0], 0.5F);
    EXPECT_FLOAT_EQ(parameters.clearcoat_roughness.transform[2][1], 0.25F);
}

// A texture index outside of the model's textures must not be read out of bounds.
TEST(MaterialParametersClearcoatTest, InvalidTextureIndexHasNoImage) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    tinygltf::Value::Object clearcoat;
    clearcoat["clearcoatFactor"] = tinygltf::Value(1.0);
    clearcoat["clearcoatTexture"] = MakeExtensionTextureInfo(5, 0);
    material.extensions["KHR_materials_clearcoat"] = tinygltf::Value(clearcoat);
    MaterialParameters parameters;

    ProcessClearcoatExtension(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.clearcoat_factor, 1.0F);
    EXPECT_FALSE(parameters.clearcoat.HasImage());
}

// KHR_materials_unlit disables all lighting, so the clear coat must be ignored.
TEST(MaterialParametersClearcoatTest, UnlitMaterialIgnoresClearcoat) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    tinygltf::Value::Object clearcoat;
    clearcoat["clearcoatFactor"] = tinygltf::Value(1.0);
    material.extensions["KHR_materials_clearcoat"] = tinygltf::Value(clearcoat);
    material.extensions["KHR_materials_unlit"] = tinygltf::Value(tinygltf::Value::Object());
    MaterialParameters parameters;

    ProcessClearcoatExtension(parameters, material, model);

    EXPECT_FLOAT_EQ(parameters.clearcoat_factor, 0.0F);
}

TEST(MaterialParametersEmissiveStrengthTest, StrengthIsReadFromExtension) {
    tinygltf::Material material;
    EXPECT_FLOAT_EQ(GetEmissiveStrength(material), 1.0F);

    tinygltf::Value::Object emissive_strength;
    emissive_strength["emissiveStrength"] = tinygltf::Value(5.0);
    material.extensions["KHR_materials_emissive_strength"] = tinygltf::Value(emissive_strength);
    EXPECT_FLOAT_EQ(GetEmissiveStrength(material), 5.0F);

    material.extensions["KHR_materials_unlit"] = tinygltf::Value(tinygltf::Value::Object());
    EXPECT_FLOAT_EQ(GetEmissiveStrength(material), 1.0F);
}

TEST(MaterialParametersEmissiveStrengthTest, ExtensionWithoutStrengthUsesDefault) {
    tinygltf::Material material;
    material.extensions["KHR_materials_emissive_strength"] = tinygltf::Value(tinygltf::Value::Object());
    EXPECT_FLOAT_EQ(GetEmissiveStrength(material), 1.0F);
}

TEST(MaterialParametersUnlitTest, UnlitIsDetectedFromExtension) {
    tinygltf::Material material;
    EXPECT_FALSE(IsUnlit(material));

    material.extensions["KHR_materials_unlit"] = tinygltf::Value(tinygltf::Value::Object());
    EXPECT_TRUE(IsUnlit(material));
}

TEST(MaterialParametersExtractTest, DefaultsAreTheGltfDefaults) {
    const MaterialParameters parameters = ExtractMaterialParameters(tinygltf::Model(), tinygltf::Material());

    EXPECT_EQ(parameters.base_color_factor, glm::vec4(1.0F));
    EXPECT_FLOAT_EQ(parameters.metallic_factor, 1.0F);
    EXPECT_FLOAT_EQ(parameters.roughness_factor, 1.0F);
    EXPECT_EQ(parameters.emissive_factor, glm::vec3(0.0F));
    EXPECT_FLOAT_EQ(parameters.ior, 1.5F);
    EXPECT_FLOAT_EQ(parameters.specular_factor, 1.0F);
    EXPECT_EQ(parameters.alpha_mode, AlphaMode::kOpaque);
    EXPECT_FLOAT_EQ(parameters.alpha_cutoff, 0.5F);
    EXPECT_FALSE(parameters.double_sided);
    EXPECT_FALSE(parameters.base_color.HasImage());
}

TEST(MaterialParametersExtractTest, PbrValuesAndTexturesArePropagated) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    material.pbrMetallicRoughness.baseColorFactor = {0.1, 0.2, 0.3, 0.4};
    material.pbrMetallicRoughness.baseColorTexture.index = 0;
    material.pbrMetallicRoughness.baseColorTexture.texCoord = 1;
    material.pbrMetallicRoughness.metallicFactor = 0.25;
    material.pbrMetallicRoughness.roughnessFactor = 0.75;
    material.pbrMetallicRoughness.metallicRoughnessTexture.index = 0;
    material.emissiveFactor = {1.0, 0.5, 0.0};
    material.emissiveTexture.index = 0;
    material.occlusionTexture.index = 0;
    material.occlusionTexture.strength = 0.5;
    material.doubleSided = true;

    const MaterialParameters parameters = ExtractMaterialParameters(model, material);

    EXPECT_EQ(parameters.base_color_factor, glm::vec4(0.1F, 0.2F, 0.3F, 0.4F));
    EXPECT_EQ(parameters.base_color.image_source, kImageSource);
    EXPECT_EQ(parameters.base_color.coord_set, 1U);
    EXPECT_FLOAT_EQ(parameters.metallic_factor, 0.25F);
    EXPECT_FLOAT_EQ(parameters.roughness_factor, 0.75F);
    EXPECT_EQ(parameters.metallic_roughness.image_source, kImageSource);
    EXPECT_EQ(parameters.emissive_factor, glm::vec3(1.0F, 0.5F, 0.0F));
    EXPECT_EQ(parameters.emissive.image_source, kImageSource);
    EXPECT_EQ(parameters.occlusion.image_source, kImageSource);
    EXPECT_FLOAT_EQ(parameters.occlusion_strength, 0.5F);
    EXPECT_TRUE(parameters.double_sided);
}

TEST(MaterialParametersExtractTest, EmissiveStrengthScalesTheEmissiveFactor) {
    tinygltf::Material material;
    material.emissiveFactor = {1.0, 0.5, 0.25};
    tinygltf::Value::Object emissive_strength;
    emissive_strength["emissiveStrength"] = tinygltf::Value(4.0);
    material.extensions["KHR_materials_emissive_strength"] = tinygltf::Value(emissive_strength);

    EXPECT_EQ(ExtractMaterialParameters(tinygltf::Model(), material).emissive_factor, glm::vec3(4.0F, 2.0F, 1.0F));
}

TEST(MaterialParametersExtractTest, IorAndSpecularExtensionsAreRead) {
    const tinygltf::Model model = MakeModelWithOneTexture();
    tinygltf::Material material;
    tinygltf::Value::Object ior;
    ior["ior"] = tinygltf::Value(1.33);
    material.extensions["KHR_materials_ior"] = tinygltf::Value(ior);
    tinygltf::Value::Object specular;
    specular["specularFactor"] = tinygltf::Value(0.5);
    tinygltf::Value::Array color;
    color.emplace_back(0.1);
    color.emplace_back(0.2);
    color.emplace_back(0.3);
    specular["specularColorFactor"] = tinygltf::Value(color);
    specular["specularColorTexture"] = MakeExtensionTextureInfo(0, 1);
    material.extensions["KHR_materials_specular"] = tinygltf::Value(specular);

    const MaterialParameters parameters = ExtractMaterialParameters(model, material);

    EXPECT_FLOAT_EQ(parameters.ior, 1.33F);
    EXPECT_FLOAT_EQ(parameters.specular_factor, 0.5F);
    EXPECT_NEAR(parameters.specular_color_factor.g, 0.2F, 1e-6F);
    EXPECT_EQ(parameters.specular_color.image_source, kImageSource);
    EXPECT_EQ(parameters.specular_color.coord_set, 1U);
    EXPECT_FALSE(parameters.specular.HasImage());
}

TEST(MaterialParametersExtractTest, UnlitMaterialIgnoresIorAndSpecular) {
    tinygltf::Material material;
    tinygltf::Value::Object ior;
    ior["ior"] = tinygltf::Value(1.33);
    material.extensions["KHR_materials_ior"] = tinygltf::Value(ior);
    tinygltf::Value::Object specular;
    specular["specularFactor"] = tinygltf::Value(0.5);
    material.extensions["KHR_materials_specular"] = tinygltf::Value(specular);
    material.extensions["KHR_materials_unlit"] = tinygltf::Value(tinygltf::Value::Object());

    const MaterialParameters parameters = ExtractMaterialParameters(tinygltf::Model(), material);

    EXPECT_TRUE(parameters.is_unlit);
    EXPECT_FLOAT_EQ(parameters.ior, 1.5F);
    EXPECT_FLOAT_EQ(parameters.specular_factor, 1.0F);
}

TEST(MaterialParametersExtractTest, OutOfRangeTextureIndexHasNoImage) {
    tinygltf::Material material;
    material.pbrMetallicRoughness.baseColorTexture.index = 7;

    EXPECT_FALSE(ExtractMaterialParameters(MakeModelWithOneTexture(), material).base_color.HasImage());
}

TEST(MaterialParametersAlphaTest, AlphaModesAreMapped) {
    tinygltf::Material material;
    EXPECT_EQ(GetAlphaMode(material), AlphaMode::kOpaque);
    material.alphaMode = "MASK";
    EXPECT_EQ(GetAlphaMode(material), AlphaMode::kMask);
    material.alphaMode = "BLEND";
    EXPECT_EQ(GetAlphaMode(material), AlphaMode::kBlend);
    material.alphaMode = "unknown";
    EXPECT_EQ(GetAlphaMode(material), AlphaMode::kOpaque);
}

TEST(MaterialParametersAlphaTest, ZeroCutoffFallsBackToTheDefault) {
    tinygltf::Material material;
    material.alphaCutoff = 0.25;
    EXPECT_FLOAT_EQ(GetAlphaCutoff(material), 0.25F);
    material.alphaCutoff = 0.0;
    EXPECT_FLOAT_EQ(GetAlphaCutoff(material), 0.5F);
}

TEST(MaterialParametersUvTransformTest, WithoutExtensionIsIdentity) { EXPECT_EQ(GetUVTransformation(tinygltf::ExtensionMap()), glm::mat3(1.0F)); }

TEST(MaterialParametersUvTransformTest, ComposesTranslationRotationAndScale) {
    tinygltf::Value::Object transform;
    tinygltf::Value::Array offset;
    offset.emplace_back(0.5);
    offset.emplace_back(0.0);
    tinygltf::Value::Array scale;
    scale.emplace_back(2.0);
    scale.emplace_back(3.0);
    transform["offset"] = tinygltf::Value(offset);
    transform["scale"] = tinygltf::Value(scale);
    transform["rotation"] = tinygltf::Value(1.5707963267948966);
    tinygltf::ExtensionMap extensions;
    extensions["KHR_texture_transform"] = tinygltf::Value(transform);

    const glm::mat3 matrix = GetUVTransformation(extensions);
    // UV (1, 0): scaled to (2, 0), rotated by +90 degrees in the extension's convention to (0, -2), offset to (0.5, -2).
    const glm::vec3 uv = matrix * glm::vec3(1.0F, 0.0F, 1.0F);

    EXPECT_NEAR(uv.x, 0.5F, 1e-5F);
    EXPECT_NEAR(uv.y, -2.0F, 1e-5F);
}

}  // namespace
}  // namespace vecosim::render
