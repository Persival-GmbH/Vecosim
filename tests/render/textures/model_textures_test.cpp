// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/model_textures.h"

#include <gtest/gtest.h>

#include "textures/fake_texture_uploader.h"

namespace vecosim::render {
namespace {

using test_support::FakeTextureUploader;
using test_support::MakeTexturedModel;

TEST(ModelTexturesTest, NothingIsUploadedOnConstruction) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const ModelTextures textures(MakeTexturedModel(3), uploader);

    EXPECT_TRUE(uploader->uploaded_widths.empty());
    EXPECT_FALSE(textures.IsComplete());
    EXPECT_EQ(textures.PendingCount(), 3U);
    EXPECT_EQ(textures.TextureForImage(0), 0U);
}

TEST(ModelTexturesTest, UploadAllUploadsEveryTextureInOrder) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(MakeTexturedModel(3), uploader);

    textures.UploadAll();

    EXPECT_TRUE(textures.IsComplete());
    EXPECT_EQ(uploader->uploaded_widths, (std::vector<int> {1, 2, 3}));
    EXPECT_EQ(textures.TextureForImage(0), FakeTextureUploader::kFirstName);
    EXPECT_EQ(textures.TextureForImage(2), FakeTextureUploader::kFirstName + 2);
}

TEST(ModelTexturesTest, UploadNextRespectsTheBudget) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(MakeTexturedModel(5), uploader);

    EXPECT_EQ(textures.UploadNext(2), 2);
    EXPECT_EQ(textures.PendingCount(), 3U);
    EXPECT_EQ(textures.UploadNext(2), 2);
    EXPECT_EQ(textures.UploadNext(2), 1);
    EXPECT_TRUE(textures.IsComplete());
    EXPECT_EQ(textures.UploadNext(2), 0);
    EXPECT_EQ(uploader->uploaded_widths.size(), 5U);
}

TEST(ModelTexturesTest, ZeroBudgetUploadsNothing) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(MakeTexturedModel(2), uploader);

    EXPECT_EQ(textures.UploadNext(0), 0);
    EXPECT_EQ(textures.PendingCount(), 2U);
}

// Several glTF textures may share one image (with different samplers); the image is uploaded once.
TEST(ModelTexturesTest, SharedImageSourceIsUploadedOnce) {
    auto model = MakeTexturedModel(1);
    model->textures.push_back(model->textures[0]);
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(model, uploader);

    EXPECT_EQ(textures.UploadNext(5), 1);
    EXPECT_TRUE(textures.IsComplete());
}

TEST(ModelTexturesTest, UnusableImagesAreMarkedUnavailableWithoutCountingAgainstTheBudget) {
    auto model = MakeTexturedModel(3);
    model->images[0].image.clear();  // not decoded
    model->textures[1].source = 7;   // no such image
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(model, uploader);

    EXPECT_EQ(textures.UploadNext(1), 1);

    EXPECT_TRUE(textures.IsComplete());
    EXPECT_TRUE(textures.IsUnavailable(0));
    EXPECT_TRUE(textures.IsUnavailable(7));
    EXPECT_EQ(textures.TextureForImage(0), 0U);
    EXPECT_NE(textures.TextureForImage(2), 0U);
    EXPECT_EQ(textures.Warnings().size(), 2U) << "every unusable image is reported";
}

TEST(ModelTexturesTest, FailedUploadsAreUnavailable) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    uploader->fail_uploads = true;
    ModelTextures textures(MakeTexturedModel(1), uploader);

    textures.UploadAll();

    EXPECT_TRUE(textures.IsUnavailable(0));
    EXPECT_EQ(textures.TextureForImage(0), 0U);
    ASSERT_EQ(textures.Warnings().size(), 1U);
    EXPECT_NE(textures.Warnings()[0].find("image 0"), std::string::npos);
}

TEST(ModelTexturesTest, DestructionDeletesTheUploadedTextures) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    {
        ModelTextures textures(MakeTexturedModel(2), uploader);
        textures.UploadAll();
    }
    EXPECT_EQ(uploader->deleted, (std::vector<GLuint> {FakeTextureUploader::kFirstName, FakeTextureUploader::kFirstName + 1}));
}

TEST(ModelTexturesTest, TheSamplerOfTheTextureIsUsed) {
    auto model = MakeTexturedModel(1);
    tinygltf::Sampler sampler;
    sampler.minFilter = TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR;
    sampler.wrapS = TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE;
    model->samplers.push_back(sampler);
    model->textures[0].sampler = 0;
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(model, uploader);

    textures.UploadAll();

    ASSERT_EQ(uploader->samplings.size(), 1U);
    EXPECT_EQ(uploader->samplings[0].min_filter, GL_LINEAR_MIPMAP_LINEAR);
    EXPECT_TRUE(uploader->samplings[0].generate_mipmaps);
    EXPECT_EQ(uploader->samplings[0].wrap_s, GL_CLAMP_TO_EDGE);
}

// A block-compressed version of image 0 of MakeTexturedModel(): one opaque white pixel.
std::shared_ptr<const texture::CompressedImages> CompressedFirstImage(const std::size_t image_count) {
    auto images = std::make_shared<texture::CompressedImages>(image_count);
    (*images)[0] = texture::CompressWithMipmaps(texture::RgbaImage {1, 1, {255, 255, 255, 255}});
    return images;
}

TEST(ModelTexturesTest, CompressedImagesAreUploadedFromTheirCompressedTexture) {
    auto model = MakeTexturedModel(2);
    model->images[0].image.clear();  // released after compression
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(model, uploader, CompressedFirstImage(2));

    textures.UploadAll();

    EXPECT_EQ(uploader->compressed_widths, (std::vector<int> {1}));
    EXPECT_EQ(uploader->uploaded_widths, (std::vector<int> {2})) << "image 1 has no compressed texture";
    EXPECT_EQ(textures.TextureForImage(0), FakeTextureUploader::kFirstName);
    EXPECT_FALSE(textures.IsUnavailable(0));
    EXPECT_TRUE(textures.Warnings().empty());
}

TEST(ModelTexturesTest, CompressedUploadsCountAgainstTheBudget) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(MakeTexturedModel(2), uploader, CompressedFirstImage(2));

    EXPECT_EQ(textures.UploadNext(1), 1);
    EXPECT_EQ(textures.PendingCount(), 1U);
}

TEST(ModelTexturesTest, FailedCompressedUploadsAreUnavailable) {
    auto model = MakeTexturedModel(1);
    model->images[0].image.clear();
    const auto uploader = std::make_shared<FakeTextureUploader>();
    uploader->fail_compressed_uploads = true;
    ModelTextures textures(model, uploader, CompressedFirstImage(1));

    textures.UploadAll();

    EXPECT_TRUE(textures.IsUnavailable(0));
    EXPECT_TRUE(uploader->uploaded_widths.empty());
    ASSERT_EQ(textures.Warnings().size(), 1U);
    EXPECT_NE(textures.Warnings()[0].find("block compression"), std::string::npos);
}

TEST(ModelTexturesTest, CompressedImagesShorterThanTheImagesAreIgnoredForTheRest) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    ModelTextures textures(MakeTexturedModel(3), uploader, CompressedFirstImage(1));

    textures.UploadAll();

    EXPECT_EQ(uploader->compressed_widths.size(), 1U);
    EXPECT_EQ(uploader->uploaded_widths, (std::vector<int> {2, 3}));
}

}  // namespace
}  // namespace vecosim::render
