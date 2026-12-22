// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_
#define VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_

#include <array>
#include <cstddef>
#include <optional>

#include <glad/glad.h>
#include <tiny_gltf.h>

#include "texture/block_compression.h"

namespace vecosim::render {

/**
 * @brief Sampling parameters of a model texture, from its glTF sampler.
 */
struct TextureSampling {
    GLint min_filter = GL_LINEAR;   ///< Minification filter.
    GLint mag_filter = GL_LINEAR;   ///< Magnification filter.
    GLint wrap_s = GL_REPEAT;       ///< Wrap mode of the S (U) coordinate.
    GLint wrap_t = GL_REPEAT;       ///< Wrap mode of the T (V) coordinate.
    bool generate_mipmaps = false;  ///< True if the minification filter samples mipmaps, which then have to be generated.
};

/**
 * @brief Pixel transfer parameters of a decoded glTF image.
 */
struct ImageUploadFormat {
    GLenum format = GL_RGBA;                                             ///< Pixel format, e.g. GL_RGBA.
    GLenum type = GL_UNSIGNED_BYTE;                                      ///< Component type, e.g. GL_UNSIGNED_BYTE.
    std::array<GLint, 4> swizzle {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};  ///< Texture swizzle, so gray images read as gray RGB.
};

/**
 * @brief Derives the sampling parameters of a glTF texture.
 *
 * Without a sampler (or with an invalid sampler index), glTF asks for repeat wrapping and "auto" filtering, which is
 * linear filtering here. Undefined filters of a sampler are linear as well.
 *
 * @param model The model the texture belongs to.
 * @param texture The texture.
 * @return The sampling parameters.
 */
TextureSampling SamplingFor(const tinygltf::Model& model, const tinygltf::Texture& texture);

/**
 * @brief Determines how a decoded image is transferred to OpenGL.
 * @param image The image.
 * @return The transfer parameters, or no value if the image holds no usable pixel data (missing, empty, too small
 *   for its size, or an unsupported channel count or component type).
 */
std::optional<ImageUploadFormat> UploadFormatFor(const tinygltf::Image& image);

/// GL_COMPRESSED_RGB_S3TC_DXT1_EXT of GL_EXT_texture_compression_s3tc (not in the core profile glad is generated for).
inline constexpr GLenum kCompressedRgbS3tcDxt1 = 0x83F0;
/// GL_COMPRESSED_RGBA_S3TC_DXT5_EXT of GL_EXT_texture_compression_s3tc.
inline constexpr GLenum kCompressedRgbaS3tcDxt5 = 0x83F3;
/// Name of the extension that provides BC1 and BC3 textures; every desktop driver supports it.
inline constexpr const char* kS3tcExtension = "GL_EXT_texture_compression_s3tc";

/**
 * @param format The block format.
 * @return The OpenGL internal format of textures in that format.
 */
GLenum CompressedInternalFormat(texture::BlockFormat format);

/**
 * @param texture The compressed texture.
 * @param sampling Sampling parameters.
 * @return The number of levels to upload: all levels if the minification filter samples mipmaps, otherwise only the
 *   full-size level; 0 if the texture is not valid (see texture::IsValid()).
 */
std::size_t UploadLevelCount(const texture::CompressedTexture& texture, const TextureSampling& sampling);

/**
 * @brief Creates and deletes model textures; the OpenGL part of the texture loaders.
 *
 * An interface so that the upload scheduling can be tested without an OpenGL context.
 */
class TextureUploader {
   public:
    TextureUploader() = default;
    virtual ~TextureUploader() = default;
    TextureUploader(const TextureUploader&) = delete;
    TextureUploader& operator=(const TextureUploader&) = delete;
    TextureUploader(TextureUploader&&) = delete;
    TextureUploader& operator=(TextureUploader&&) = delete;

    /**
     * @brief Uploads an image as a 2D texture.
     * @param image The decoded image; UploadFormatFor() must have accepted it.
     * @param format Transfer parameters from UploadFormatFor().
     * @param sampling Sampling parameters.
     * @return The texture name, 0 on failure.
     */
    virtual GLuint CreateTexture(const tinygltf::Image& image, const ImageUploadFormat& format, const TextureSampling& sampling) = 0;

    /**
     * @brief Uploads a block-compressed texture with its mipmap levels into immutable storage.
     *
     * A copy only: unlike CreateTexture(), nothing is compressed or generated on the calling thread.
     *
     * @param texture The texture.
     * @param sampling Sampling parameters; levels other than the full-size one are uploaded only for mipmap filters.
     * @return The texture name, 0 on failure (invalid texture, format not supported by the GPU, too large or out of
     *   video memory).
     */
    virtual GLuint CreateCompressedTexture(const texture::CompressedTexture& texture, const TextureSampling& sampling) = 0;

    /**
     * @brief Deletes a texture created by CreateTexture().
     * @param texture The texture name.
     */
    virtual void DeleteTexture(GLuint texture) = 0;
};

/**
 * @brief Uploads textures with OpenGL. Requires the OpenGL context to be current on every call.
 */
class GlTextureUploader final : public TextureUploader {
   public:
    GLuint CreateTexture(const tinygltf::Image& image, const ImageUploadFormat& format, const TextureSampling& sampling) override;
    GLuint CreateCompressedTexture(const texture::CompressedTexture& texture, const TextureSampling& sampling) override;
    void DeleteTexture(GLuint texture) override;

   private:
    /// True if the GPU supports BC1 and BC3 textures; asked on first use, when the context is current.
    bool SupportsS3tc();

    std::optional<bool> s3tc_supported_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_
