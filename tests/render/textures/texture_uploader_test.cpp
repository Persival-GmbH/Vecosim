// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/texture_uploader.h"

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

tinygltf::Image MakeImage(const int width, const int height, const int component, const int pixel_type, const std::size_t bytes_per_component) {
    tinygltf::Image image;
    image.width = width;
    image.height = height;
    image.component = component;
    image.pixel_type = pixel_type;
    image.image.resize(static_cast<std::size_t>(width * height * component) * bytes_per_component);
    return image;
}

TEST(TextureSamplingTest, TextureWithoutSamplerRepeatsAndFiltersLinearly) {
    const TextureSampling sampling = SamplingFor(tinygltf::Model(), tinygltf::Texture());

    EXPECT_EQ(sampling.min_filter, GL_LINEAR);
    EXPECT_EQ(sampling.mag_filter, GL_LINEAR);
    EXPECT_EQ(sampling.wrap_s, GL_REPEAT);
    EXPECT_EQ(sampling.wrap_t, GL_REPEAT);
    EXPECT_FALSE(sampling.generate_mipmaps);
}

TEST(TextureSamplingTest, SamplerValuesAreUsed) {
    tinygltf::Model model;
    tinygltf::Sampler sampler;
    sampler.minFilter = TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR;
    sampler.magFilter = TINYGLTF_TEXTURE_FILTER_NEAREST;
    sampler.wrapS = TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT;
    sampler.wrapT = TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE;
    model.samplers.push_back(sampler);
    tinygltf::Texture texture;
    texture.sampler = 0;

    const TextureSampling sampling = SamplingFor(model, texture);

    EXPECT_EQ(sampling.min_filter, GL_NEAREST_MIPMAP_LINEAR);
    EXPECT_EQ(sampling.mag_filter, GL_NEAREST);
    EXPECT_EQ(sampling.wrap_s, GL_MIRRORED_REPEAT);
    EXPECT_EQ(sampling.wrap_t, GL_CLAMP_TO_EDGE);
    EXPECT_TRUE(sampling.generate_mipmaps);
}

TEST(TextureSamplingTest, UndefinedOrInvalidValuesFallBack) {
    tinygltf::Model model;
    tinygltf::Sampler sampler;  // filters undefined (-1)
    sampler.wrapS = 12345;
    model.samplers.push_back(sampler);
    tinygltf::Texture texture;
    texture.sampler = 0;

    const TextureSampling sampling = SamplingFor(model, texture);

    EXPECT_EQ(sampling.min_filter, GL_LINEAR);
    EXPECT_EQ(sampling.mag_filter, GL_LINEAR);
    EXPECT_EQ(sampling.wrap_s, GL_REPEAT);

    texture.sampler = 3;  // no such sampler
    EXPECT_EQ(SamplingFor(model, texture).wrap_t, GL_REPEAT);
}

TEST(TextureUploadFormatTest, RgbaBytes) {
    const auto format = UploadFormatFor(MakeImage(2, 2, 4, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, 1));

    ASSERT_TRUE(format.has_value());
    EXPECT_EQ(format->format, static_cast<GLenum>(GL_RGBA));
    EXPECT_EQ(format->type, static_cast<GLenum>(GL_UNSIGNED_BYTE));
    EXPECT_EQ(format->swizzle[3], GL_ALPHA);
}

TEST(TextureUploadFormatTest, GrayImagesAreSwizzledToGrayRgb) {
    const auto gray = UploadFormatFor(MakeImage(3, 1, 1, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, 1));
    ASSERT_TRUE(gray.has_value());
    EXPECT_EQ(gray->format, static_cast<GLenum>(GL_RED));
    EXPECT_EQ(gray->swizzle[1], GL_RED);
    EXPECT_EQ(gray->swizzle[3], GL_ONE);

    const auto gray_alpha = UploadFormatFor(MakeImage(3, 1, 2, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, 1));
    ASSERT_TRUE(gray_alpha.has_value());
    EXPECT_EQ(gray_alpha->format, static_cast<GLenum>(GL_RG));
    EXPECT_EQ(gray_alpha->swizzle[3], GL_GREEN);
}

TEST(TextureUploadFormatTest, SixteenBitAndFloatImages) {
    const auto sixteen_bit = UploadFormatFor(MakeImage(1, 1, 3, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT, 2));
    ASSERT_TRUE(sixteen_bit.has_value());
    EXPECT_EQ(sixteen_bit->type, static_cast<GLenum>(GL_UNSIGNED_SHORT));
    EXPECT_EQ(sixteen_bit->format, static_cast<GLenum>(GL_RGB));

    const auto floating = UploadFormatFor(MakeImage(1, 1, 4, TINYGLTF_COMPONENT_TYPE_FLOAT, 4));
    ASSERT_TRUE(floating.has_value());
    EXPECT_EQ(floating->type, static_cast<GLenum>(GL_FLOAT));
}

TEST(TextureUploadFormatTest, UnusableImagesAreRejected) {
    EXPECT_FALSE(UploadFormatFor(tinygltf::Image()).has_value());

    auto truncated = MakeImage(4, 4, 4, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, 1);
    truncated.image.resize(10);
    EXPECT_FALSE(UploadFormatFor(truncated).has_value());

    EXPECT_FALSE(UploadFormatFor(MakeImage(1, 1, 5, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, 1)).has_value());
    EXPECT_FALSE(UploadFormatFor(MakeImage(1, 1, 4, TINYGLTF_COMPONENT_TYPE_INT, 4)).has_value());
}

TEST(CompressedUploadTest, BlockFormatsMapToS3tcFormats) {
    EXPECT_EQ(CompressedInternalFormat(texture::BlockFormat::kBc1), kCompressedRgbS3tcDxt1);
    EXPECT_EQ(CompressedInternalFormat(texture::BlockFormat::kBc3), kCompressedRgbaS3tcDxt5);
}

TEST(CompressedUploadTest, MipmapsAreUploadedOnlyForMipmapFilters) {
    const texture::CompressedTexture texture = texture::CompressWithMipmaps(texture::RgbaImage {8, 4, std::vector<std::uint8_t>(std::size_t {8} * 4 * 4, 255)});
    TextureSampling sampling;

    sampling.generate_mipmaps = true;
    EXPECT_EQ(UploadLevelCount(texture, sampling), 4U);  // 8x4, 4x2, 2x1, 1x1
    sampling.generate_mipmaps = false;
    EXPECT_EQ(UploadLevelCount(texture, sampling), 1U);
}

TEST(CompressedUploadTest, InvalidTexturesUploadNothing) {
    texture::CompressedTexture texture = texture::CompressWithMipmaps(texture::RgbaImage {4, 4, std::vector<std::uint8_t>(std::size_t {4} * 4 * 4, 255)});
    texture.levels[0].data.resize(3);

    EXPECT_EQ(UploadLevelCount(texture, TextureSampling {}), 0U);
    EXPECT_EQ(UploadLevelCount(texture::CompressedTexture {}, TextureSampling {}), 0U);
}

}  // namespace
}  // namespace vecosim::render
