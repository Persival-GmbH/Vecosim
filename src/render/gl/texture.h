// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_TEXTURE_H_
#define VECOSIM_RENDER_GL_TEXTURE_H_

#include <cstdint>

#include <glad/glad.h>

#include "render/gl/unique_gl_name.h"

namespace vecosim::render {

/**
 * @brief An OpenGL texture used as render target or lookup table: 2D, multisampled 2D or 2D array, without initial
 * content.
 *
 * Move-only; the texture is deleted when the object is destroyed (with the creating context current).
 */
class Texture {
   public:
    /// Kind of texture.
    enum class Type : std::uint8_t {
        kTexture2D,             ///< Standard 2D texture.
        kTexture2DMultisample,  ///< Multisampled 2D texture for anti-aliasing.
        kTexture2DArray         ///< Array of 2D textures.
    };

    /// Internal format of the texture.
    enum class Format : std::uint8_t {
        kRgba8,    ///< 8-bit per channel RGBA.
        kRgba16F,  ///< 16-bit floating point per channel RGBA.
        kRgba32F,  ///< 32-bit floating point per channel RGBA.
        kRg32I,    ///< 32-bit integer red and green channels.
        kR8,       ///< 8-bit red channel.
        kDepth24,  ///< 24-bit depth component.
        kDepth32F  ///< 32-bit floating point depth component.
    };

    /**
     * @brief Sampling parameters of a texture.
     *
     * @note Integer-format textures (e.g. GL_RG32I) require GL_NEAREST filtering. Linear filtering on an integer
     * texture makes it incomplete, and spec-conformant drivers (e.g. Mesa) then return zeros from every lookup. Use
     * Nearest() for integer formats.
     */
    struct SamplerDesc {
        GLint min_filter = GL_LINEAR;     ///< Minification filter.
        GLint mag_filter = GL_LINEAR;     ///< Magnification filter.
        GLint wrap_s = GL_CLAMP_TO_EDGE;  ///< Wrap mode of the S (U) coordinate.
        GLint wrap_t = GL_CLAMP_TO_EDGE;  ///< Wrap mode of the T (V) coordinate.

        /// @return Nearest-neighbor filtering with clamp-to-edge wrapping, required for integer formats.
        [[nodiscard]] static SamplerDesc Nearest() {
            SamplerDesc desc;
            desc.min_filter = GL_NEAREST;
            desc.mag_filter = GL_NEAREST;
            return desc;
        }
    };

    /**
     * @brief Creates the texture. Requires a current OpenGL context.
     * @param type Kind of texture.
     * @param format Internal format.
     * @param width Width in pixels.
     * @param height Height in pixels.
     * @param sampler_desc Sampling parameters (ignored for multisampled textures).
     * @param samples Samples per texel of a multisampled texture.
     * @param depth Number of layers of a 2D array texture.
     */
    Texture(Type type, Format format, int width, int height, const SamplerDesc& sampler_desc, int samples = 1, int depth = 1);

    /**
     * @brief Binds the texture to a texture unit (and makes that unit active).
     * @param slot Texture unit index.
     */
    void Bind(GLuint slot = 0) const;

    /// @brief Unbinds any texture from the target of this texture on the active unit.
    void Unbind() const;

    /**
     * @brief Reallocates the storage with a new size; the content becomes undefined.
     * @param width New width in pixels.
     * @param height New height in pixels.
     */
    void Resize(int width, int height);

    /// @return The OpenGL texture name.
    [[nodiscard]] GLuint GetTexture() const;

    /// @return The OpenGL texture target, e.g. GL_TEXTURE_2D.
    [[nodiscard]] GLenum GetTextureType() const;

    /// @return Width in pixels.
    [[nodiscard]] int Width() const { return width_; }

    /// @return Height in pixels.
    [[nodiscard]] int Height() const { return height_; }

    /**
     * @param format A texture format.
     * @return The OpenGL internal format, e.g. GL_RGBA16F.
     */
    static GLenum InternalFormat(Format format);

    /**
     * @param format A texture format.
     * @return The OpenGL pixel format of transfers, e.g. GL_RGBA.
     */
    static GLenum PixelFormat(Format format);

    /**
     * @param format A texture format.
     * @return The OpenGL component type of transfers, e.g. GL_FLOAT.
     */
    static GLenum PixelType(Format format);

    /**
     * @param type A texture type.
     * @return The OpenGL texture target, e.g. GL_TEXTURE_2D_MULTISAMPLE.
     */
    static GLenum Target(Type type);

   private:
    void Allocate() const;

    UniqueTexture texture_;
    Type type_;
    Format format_;
    int width_;
    int height_;
    int samples_;
    int depth_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_TEXTURE_H_
