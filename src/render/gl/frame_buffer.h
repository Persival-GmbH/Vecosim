// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_FRAME_BUFFER_H_
#define VECOSIM_RENDER_GL_FRAME_BUFFER_H_

#include <cstdint>
#include <vector>

#include <glad/glad.h>

#include "render/gl/texture.h"
#include "render/gl/unique_gl_name.h"

namespace vecosim::render {

/**
 * @brief An OpenGL framebuffer object with texture attachments.
 *
 * Move-only; the framebuffer is deleted when the object is destroyed. The window-system framebuffer is never bound
 * by this class: helpers that would bind framebuffer 0 take the framebuffer to restore instead, because a
 * QOpenGLWidget renders into a framebuffer object chosen by Qt.
 */
class FrameBuffer {
   public:
    /// Framebuffer binding target.
    enum class BindingTarget : std::uint8_t {
        kFrameBufferTarget,      ///< GL_FRAMEBUFFER.
        kDrawFrameBufferTarget,  ///< GL_DRAW_FRAMEBUFFER.
        kReadFrameBufferTarget   ///< GL_READ_FRAMEBUFFER.
    };

    /// @brief Creates a framebuffer object. Requires a current OpenGL context.
    FrameBuffer();

    /**
     * @brief Binds the framebuffer.
     * @param target The binding target.
     */
    void Bind(BindingTarget target) const;

    /**
     * @brief Attaches a color texture (level 0). Leaves the framebuffer bound to GL_FRAMEBUFFER.
     * @param texture The texture.
     * @param slot Color attachment index (0 for GL_COLOR_ATTACHMENT0).
     */
    void AttachColorTexture(const Texture& texture, GLuint slot = 0) const;

    /**
     * @brief Attaches a depth texture (level 0). Leaves the framebuffer bound to GL_FRAMEBUFFER.
     * @param texture The depth texture.
     */
    void AttachDepthTexture(const Texture& texture) const;

    /**
     * @brief Selects the color attachments written by fragment shader outputs of the bound draw framebuffer.
     * @param buffers Attachments, e.g. {GL_COLOR_ATTACHMENT0}.
     */
    static void SetDrawBuffers(const std::vector<GLenum>& buffers);

    /**
     * @brief Checks the completeness of this framebuffer. Leaves it bound to GL_FRAMEBUFFER.
     * @return GL_FRAMEBUFFER_COMPLETE or the incompleteness reason.
     */
    [[nodiscard]] GLenum Status() const;

    /// @return The OpenGL framebuffer name.
    [[nodiscard]] GLuint Id() const { return frame_buffer_.Get(); }

    /**
     * @brief Copies (and resolves, if multisampled) a color attachment into another framebuffer of the same size.
     * @param source Framebuffer to read from.
     * @param source_attachment Color attachment index to read.
     * @param target_framebuffer Name of the framebuffer to write to.
     * @param target_attachment Color attachment index to write.
     * @param width Width of the copied region.
     * @param height Height of the copied region.
     * @param filter GL_NEAREST or GL_LINEAR.
     */
    static void BlitColorAttachment(const FrameBuffer& source, int source_attachment, GLuint target_framebuffer, int target_attachment, int width, int height,
                                    GLenum filter = GL_NEAREST);

   private:
    UniqueFrameBuffer frame_buffer_;
};

/**
 * @brief Returns a readable name of a framebuffer status.
 * @param status Result of glCheckFramebufferStatus().
 * @return E.g. "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE".
 */
const char* FrameBufferStatusName(GLenum status);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_FRAME_BUFFER_H_
