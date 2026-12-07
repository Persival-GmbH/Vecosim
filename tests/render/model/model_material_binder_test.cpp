// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/model_material_binder.h"

#include <map>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr GLuint kWhite = 11;
constexpr GLuint kBlack = 12;
constexpr FallbackTextures kFallbacks {kWhite, kBlack};
constexpr int kUploadedSource = 0;
constexpr int kPendingSource = 1;
constexpr GLuint kUploadedTexture = 42;

ImageTextureLookup Lookup() {
    return [](const int image_source) -> GLuint { return image_source == kUploadedSource ? kUploadedTexture : 0; };
}

MaterialTexture TextureOf(const int image_source) {
    MaterialTexture texture;
    texture.image_source = image_source;
    return texture;
}

TEST(MaterialBinderResolveTest, MaterialWithoutTexturesUsesTheWhiteFallback) {
    const MaterialTextureNames names = ResolveMaterialTextures(MaterialParameters(), Lookup(), kFallbacks);

    EXPECT_EQ(names.base_color, kWhite);
    EXPECT_EQ(names.metallic_roughness, kWhite);
    EXPECT_EQ(names.emissive, kWhite);
    EXPECT_EQ(names.occlusion, kWhite);
    EXPECT_EQ(names.normal, kWhite);
    EXPECT_FALSE(names.has_normal_texture);
    EXPECT_EQ(names.specular, kWhite);
    EXPECT_EQ(names.specular_color, kWhite);
    EXPECT_EQ(names.clearcoat, kWhite);
    EXPECT_EQ(names.clearcoat_roughness, kWhite);
}

TEST(MaterialBinderResolveTest, UploadedTexturesAreBound) {
    MaterialParameters parameters;
    parameters.base_color = TextureOf(kUploadedSource);
    parameters.normal = TextureOf(kUploadedSource);
    parameters.clearcoat = TextureOf(kUploadedSource);

    const MaterialTextureNames names = ResolveMaterialTextures(parameters, Lookup(), kFallbacks);

    EXPECT_EQ(names.base_color, kUploadedTexture);
    EXPECT_EQ(names.normal, kUploadedTexture);
    EXPECT_TRUE(names.has_normal_texture);
    EXPECT_EQ(names.clearcoat, kUploadedTexture);
}

// While textures stream in, a referenced but not yet uploaded normal map must not perturb the normals.
TEST(MaterialBinderResolveTest, PendingNormalMapIsSwitchedOff) {
    MaterialParameters parameters;
    parameters.normal = TextureOf(kPendingSource);

    const MaterialTextureNames names = ResolveMaterialTextures(parameters, Lookup(), kFallbacks);

    EXPECT_FALSE(names.has_normal_texture);
}

// A referenced but missing emissive texture falls back to black, so that the emissive factor does not make the
// whole model glow.
TEST(MaterialBinderResolveTest, PendingEmissiveTextureFallsBackToBlack) {
    MaterialParameters parameters;
    parameters.emissive = TextureOf(kPendingSource);
    parameters.base_color = TextureOf(kPendingSource);

    const MaterialTextureNames names = ResolveMaterialTextures(parameters, Lookup(), kFallbacks);

    EXPECT_EQ(names.emissive, kBlack);
    EXPECT_EQ(names.base_color, kWhite);
}

TEST(MaterialBinderResolveTest, WorksWithoutLookup) {
    MaterialParameters parameters;
    parameters.base_color = TextureOf(kUploadedSource);
    parameters.normal = TextureOf(kUploadedSource);

    const MaterialTextureNames names = ResolveMaterialTextures(parameters, nullptr, kFallbacks);

    EXPECT_EQ(names.base_color, kWhite);
    EXPECT_FALSE(names.has_normal_texture);
}

TEST(MaterialBinderParametersTest, InvalidIndicesYieldTheDefaultMaterial) {
    tinygltf::Model model;
    tinygltf::Material material;
    material.pbrMetallicRoughness.metallicFactor = 0.0;
    model.materials.push_back(material);

    const ModelMaterialBinder binder(model);

    EXPECT_EQ(binder.MaterialCount(), 1U);
    EXPECT_FLOAT_EQ(binder.Parameters(0).metallic_factor, 0.0F);
    EXPECT_FLOAT_EQ(binder.Parameters(-1).metallic_factor, 1.0F);
    EXPECT_FLOAT_EQ(binder.Parameters(5).metallic_factor, 1.0F);
}

}  // namespace
}  // namespace vecosim::render
