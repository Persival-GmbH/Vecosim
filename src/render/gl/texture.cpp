// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/texture.h"

namespace vecosim::render {

Texture::Texture(const Type type, const Format format, const int width, const int height, const SamplerDesc& sampler_desc, const int samples, const int depth)
    : texture_(CreateTextureName()), type_(type), format_(format), width_(width), height_(height), samples_(samples), depth_(depth) {
    Bind();
    Allocate();
    if (type_ != Type::kTexture2DMultisample) {
        const GLenum target = Target(type_);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, sampler_desc.min_filter);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, sampler_desc.mag_filter);
        glTexParameteri(target, GL_TEXTURE_WRAP_S, sampler_desc.wrap_s);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, sampler_desc.wrap_t);
    }
    Unbind();
}

void Texture::Allocate() const {
    const auto internal_format = InternalFormat(format_);
    switch (type_) {
        case Type::kTexture2D:
            glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal_format), width_, height_, 0, PixelFormat(format_), PixelType(format_), nullptr);
            break;
        case Type::kTexture2DMultisample:
            glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples_, internal_format, width_, height_, GL_TRUE);
            break;
        case Type::kTexture2DArray:
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, static_cast<GLint>(internal_format), width_, height_, depth_, 0, PixelFormat(format_), PixelType(format_), nullptr);
            break;
    }
}

void Texture::Bind(const GLuint slot) const {
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(Target(type_), texture_.Get());
}

void Texture::Unbind() const { glBindTexture(Target(type_), 0); }

void Texture::Resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    Bind();
    Allocate();
    Unbind();
}

GLuint Texture::GetTexture() const { return texture_.Get(); }

GLenum Texture::GetTextureType() const { return Target(type_); }

GLenum Texture::InternalFormat(const Format format) {
    switch (format) {
        case Format::kRgba8:
            return GL_RGBA8;
        case Format::kRgba16F:
            return GL_RGBA16F;
        case Format::kRgba32F:
            return GL_RGBA32F;
        case Format::kRg32I:
            return GL_RG32I;
        case Format::kR8:
            return GL_R8;
        case Format::kDepth24:
            return GL_DEPTH_COMPONENT24;
        case Format::kDepth32F:
            return GL_DEPTH_COMPONENT32F;
    }
    return GL_RGBA8;
}

GLenum Texture::PixelFormat(const Format format) {
    switch (format) {
        case Format::kRgba8:
        case Format::kRgba16F:
        case Format::kRgba32F:
            return GL_RGBA;
        case Format::kRg32I:
            return GL_RG_INTEGER;
        case Format::kR8:
            return GL_RED;
        case Format::kDepth24:
        case Format::kDepth32F:
            return GL_DEPTH_COMPONENT;
    }
    return GL_RGBA;
}

GLenum Texture::PixelType(const Format format) {
    switch (format) {
        case Format::kRgba8:
            return GL_UNSIGNED_BYTE;
        case Format::kRgba16F:
            return GL_HALF_FLOAT;
        case Format::kRgba32F:
        case Format::kR8:
        case Format::kDepth32F:
            return GL_FLOAT;
        case Format::kRg32I:
            return GL_INT;
        case Format::kDepth24:
            return GL_UNSIGNED_INT;
    }
    return GL_UNSIGNED_BYTE;
}

GLenum Texture::Target(const Type type) {
    switch (type) {
        case Type::kTexture2D:
            return GL_TEXTURE_2D;
        case Type::kTexture2DMultisample:
            return GL_TEXTURE_2D_MULTISAMPLE;
        case Type::kTexture2DArray:
            return GL_TEXTURE_2D_ARRAY;
    }
    return GL_TEXTURE_2D;
}

}  // namespace vecosim::render
