// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// These tests only check GL constants and format tables; no OpenGL context is needed.

#include "render/gl/texture.h"

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

// The default is linear filtering, which suits floating-point color and depth textures but must not be used for
// integer formats.
TEST(TextureSamplerDescTest, DefaultUsesLinearFiltering) {
    constexpr Texture::SamplerDesc kDesc;
    EXPECT_EQ(kDesc.min_filter, GL_LINEAR);
    EXPECT_EQ(kDesc.mag_filter, GL_LINEAR);
    EXPECT_EQ(kDesc.wrap_s, GL_CLAMP_TO_EDGE);
    EXPECT_EQ(kDesc.wrap_t, GL_CLAMP_TO_EDGE);
}

// Integer textures are incomplete with any filter but GL_NEAREST (OpenGL specification, section 8.17).
TEST(TextureSamplerDescTest, NearestFactoryUsesNearestFiltering) {
    const Texture::SamplerDesc desc = Texture::SamplerDesc::Nearest();
    EXPECT_EQ(desc.min_filter, GL_NEAREST);
    EXPECT_EQ(desc.mag_filter, GL_NEAREST);
}

TEST(TextureSamplerDescTest, NearestFactoryPreservesClampToEdgeWrap) {
    const Texture::SamplerDesc desc = Texture::SamplerDesc::Nearest();
    EXPECT_EQ(desc.wrap_s, GL_CLAMP_TO_EDGE);
    EXPECT_EQ(desc.wrap_t, GL_CLAMP_TO_EDGE);
}

TEST(TextureSamplerDescTest, NearestAndDefaultDiffer) {
    constexpr Texture::SamplerDesc kDefault;
    const Texture::SamplerDesc nearest = Texture::SamplerDesc::Nearest();
    EXPECT_NE(kDefault.min_filter, nearest.min_filter);
    EXPECT_NE(kDefault.mag_filter, nearest.mag_filter);
}

TEST(TextureFormatTest, InternalFormatsMatchTheFormats) {
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kRgba8), static_cast<GLenum>(GL_RGBA8));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kRgba16F), static_cast<GLenum>(GL_RGBA16F));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kRgba32F), static_cast<GLenum>(GL_RGBA32F));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kRg32I), static_cast<GLenum>(GL_RG32I));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kR8), static_cast<GLenum>(GL_R8));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kDepth24), static_cast<GLenum>(GL_DEPTH_COMPONENT24));
    EXPECT_EQ(Texture::InternalFormat(Texture::Format::kDepth32F), static_cast<GLenum>(GL_DEPTH_COMPONENT32F));
}

TEST(TextureFormatTest, IntegerFormatsTransferIntegers) {
    EXPECT_EQ(Texture::PixelFormat(Texture::Format::kRg32I), static_cast<GLenum>(GL_RG_INTEGER));
    EXPECT_EQ(Texture::PixelType(Texture::Format::kRg32I), static_cast<GLenum>(GL_INT));
}

TEST(TextureFormatTest, DepthFormatsTransferDepth) {
    EXPECT_EQ(Texture::PixelFormat(Texture::Format::kDepth24), static_cast<GLenum>(GL_DEPTH_COMPONENT));
    EXPECT_EQ(Texture::PixelFormat(Texture::Format::kDepth32F), static_cast<GLenum>(GL_DEPTH_COMPONENT));
    EXPECT_EQ(Texture::PixelType(Texture::Format::kDepth32F), static_cast<GLenum>(GL_FLOAT));
}

TEST(TextureFormatTest, TargetsMatchTheTypes) {
    EXPECT_EQ(Texture::Target(Texture::Type::kTexture2D), static_cast<GLenum>(GL_TEXTURE_2D));
    EXPECT_EQ(Texture::Target(Texture::Type::kTexture2DMultisample), static_cast<GLenum>(GL_TEXTURE_2D_MULTISAMPLE));
    EXPECT_EQ(Texture::Target(Texture::Type::kTexture2DArray), static_cast<GLenum>(GL_TEXTURE_2D_ARRAY));
}

}  // namespace
}  // namespace vecosim::render
