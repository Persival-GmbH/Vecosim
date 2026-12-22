// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/texture_uploader.h"

#include <cstddef>
#include <cstring>
#include <limits>

#include "render/gl/gl_errors.h"

namespace vecosim::render {

namespace {

constexpr GLint kDefaultUnpackAlignment = 4;

bool IsMipmapFilter(const int filter) {
    return filter == GL_NEAREST_MIPMAP_NEAREST || filter == GL_NEAREST_MIPMAP_LINEAR || filter == GL_LINEAR_MIPMAP_NEAREST || filter == GL_LINEAR_MIPMAP_LINEAR;
}

bool IsValidMinFilter(const int filter) { return filter == GL_NEAREST || filter == GL_LINEAR || IsMipmapFilter(filter); }

bool IsValidMagFilter(const int filter) { return filter == GL_NEAREST || filter == GL_LINEAR; }

bool IsValidWrap(const int wrap) { return wrap == GL_REPEAT || wrap == GL_CLAMP_TO_EDGE || wrap == GL_MIRRORED_REPEAT; }

}  // namespace

TextureSampling SamplingFor(const tinygltf::Model& model, const tinygltf::Texture& texture) {
    TextureSampling sampling;
    if (texture.sampler < 0 || static_cast<std::size_t>(texture.sampler) >= model.samplers.size()) {
        return sampling;
    }
    const auto& sampler = model.samplers[static_cast<std::size_t>(texture.sampler)];
    sampling.min_filter = IsValidMinFilter(sampler.minFilter) ? sampler.minFilter : GL_LINEAR;
    sampling.mag_filter = IsValidMagFilter(sampler.magFilter) ? sampler.magFilter : GL_LINEAR;
    sampling.wrap_s = IsValidWrap(sampler.wrapS) ? sampler.wrapS : GL_REPEAT;
    sampling.wrap_t = IsValidWrap(sampler.wrapT) ? sampler.wrapT : GL_REPEAT;
    sampling.generate_mipmaps = IsMipmapFilter(sampling.min_filter);
    return sampling;
}

GLenum CompressedInternalFormat(const texture::BlockFormat format) { return format == texture::BlockFormat::kBc1 ? kCompressedRgbS3tcDxt1 : kCompressedRgbaS3tcDxt5; }

std::size_t UploadLevelCount(const texture::CompressedTexture& texture, const TextureSampling& sampling) {
    if (!texture::IsValid(texture)) {
        return 0;
    }
    return sampling.generate_mipmaps ? texture.levels.size() : 1;
}

std::optional<ImageUploadFormat> UploadFormatFor(const tinygltf::Image& image) {
    if (image.width <= 0 || image.height <= 0 || image.image.empty()) {
        return std::nullopt;
    }
    ImageUploadFormat upload;
    std::size_t bytes_per_component = 0;
    switch (image.pixel_type) {
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            upload.type = GL_UNSIGNED_BYTE;
            bytes_per_component = 1;
            break;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            upload.type = GL_UNSIGNED_SHORT;
            bytes_per_component = 2;
            break;
        case TINYGLTF_COMPONENT_TYPE_FLOAT:
            upload.type = GL_FLOAT;
            bytes_per_component = 4;
            break;
        default:
            return std::nullopt;
    }
    switch (image.component) {
        case 1:
            upload.format = GL_RED;
            upload.swizzle = {GL_RED, GL_RED, GL_RED, GL_ONE};
            break;
        case 2:
            upload.format = GL_RG;
            upload.swizzle = {GL_RED, GL_RED, GL_RED, GL_GREEN};
            break;
        case 3:
            upload.format = GL_RGB;
            upload.swizzle = {GL_RED, GL_GREEN, GL_BLUE, GL_ONE};
            break;
        case 4:
            upload.format = GL_RGBA;
            break;
        default:
            return std::nullopt;
    }
    // Checked multiplication: the size comes from the file.
    std::size_t required_bytes = bytes_per_component * static_cast<std::size_t>(image.component);
    for (const int extent : {image.width, image.height}) {
        if (required_bytes > std::numeric_limits<std::size_t>::max() / static_cast<std::size_t>(extent)) {
            return std::nullopt;
        }
        required_bytes *= static_cast<std::size_t>(extent);
    }
    if (image.image.size() < required_bytes) {
        return std::nullopt;
    }
    return upload;
}

GLuint GlTextureUploader::CreateTexture(const tinygltf::Image& image, const ImageUploadFormat& format, const TextureSampling& sampling) {
    TakeGlErrors();  // only check the errors of this upload
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    // Rows of RGB or gray images are not necessarily 4-byte aligned.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // The driver may compress the texture, which keeps the video memory of large environments in bounds.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA, image.width, image.height, 0, format.format, format.type, image.image.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, kDefaultUnpackAlignment);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, format.swizzle.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampling.min_filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampling.mag_filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, sampling.wrap_s);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, sampling.wrap_t);
    if (sampling.generate_mipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!TakeGlErrors().empty()) {  // e.g. too large or out of memory
        glDeleteTextures(1, &texture);
        return 0;
    }
    return texture;
}

GLuint GlTextureUploader::CreateCompressedTexture(const texture::CompressedTexture& texture, const TextureSampling& sampling) {
    const std::size_t level_count = UploadLevelCount(texture, sampling);
    if (level_count == 0 || !SupportsS3tc()) {
        return 0;
    }
    TakeGlErrors();  // only check the errors of this upload
    const GLenum internal_format = CompressedInternalFormat(texture.format);
    GLuint name = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &name);
    glTextureStorage2D(name, static_cast<GLsizei>(level_count), internal_format, texture.levels.front().width, texture.levels.front().height);
    for (std::size_t level = 0; level < level_count; ++level) {
        const texture::CompressedLevel& data = texture.levels[level];
        glCompressedTextureSubImage2D(name, static_cast<GLint>(level), 0, 0, data.width, data.height, internal_format, static_cast<GLsizei>(data.data.size()), data.data.data());
    }
    glTextureParameteri(name, GL_TEXTURE_MIN_FILTER, sampling.min_filter);
    glTextureParameteri(name, GL_TEXTURE_MAG_FILTER, sampling.mag_filter);
    glTextureParameteri(name, GL_TEXTURE_WRAP_S, sampling.wrap_s);
    glTextureParameteri(name, GL_TEXTURE_WRAP_T, sampling.wrap_t);
    if (!TakeGlErrors().empty()) {  // e.g. too large or out of memory
        glDeleteTextures(1, &name);
        return 0;
    }
    return name;
}

bool GlTextureUploader::SupportsS3tc() {
    if (!s3tc_supported_) {
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        bool supported = false;
        for (GLint i = 0; i < count && !supported; ++i) {
            const auto* name = reinterpret_cast<const char*>(
                glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): OpenGL strings are bytes
            supported = name != nullptr && std::strcmp(name, kS3tcExtension) == 0;
        }
        s3tc_supported_ = supported;
    }
    return *s3tc_supported_;
}

void GlTextureUploader::DeleteTexture(const GLuint texture) { glDeleteTextures(1, &texture); }

}  // namespace vecosim::render
