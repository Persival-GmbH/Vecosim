// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_
#define VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_

#include <array>
#include <optional>

#include <glad/glad.h>
#include <tiny_gltf.h>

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
    void DeleteTexture(GLuint texture) override;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_TEXTURES_TEXTURE_UPLOADER_H_
