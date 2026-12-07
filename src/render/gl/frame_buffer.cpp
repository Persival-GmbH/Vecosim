// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/frame_buffer.h"

namespace vecosim::render {

namespace {

UniqueFrameBuffer CreateFrameBufferName() {
    GLuint name = 0;
    glGenFramebuffers(1, &name);
    return UniqueFrameBuffer(name);
}

}  // namespace

FrameBuffer::FrameBuffer() : frame_buffer_(CreateFrameBufferName()) {}

void FrameBuffer::Bind(const BindingTarget target) const {
    switch (target) {
        case BindingTarget::kFrameBufferTarget:
            glBindFramebuffer(GL_FRAMEBUFFER, frame_buffer_.Get());
            break;
        case BindingTarget::kDrawFrameBufferTarget:
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frame_buffer_.Get());
            break;
        case BindingTarget::kReadFrameBufferTarget:
            glBindFramebuffer(GL_READ_FRAMEBUFFER, frame_buffer_.Get());
            break;
    }
}

void FrameBuffer::AttachColorTexture(const Texture& texture, const GLuint slot) const {
    Bind(BindingTarget::kFrameBufferTarget);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + slot, texture.GetTexture(), 0);
}

void FrameBuffer::AttachDepthTexture(const Texture& texture) const {
    Bind(BindingTarget::kFrameBufferTarget);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, texture.GetTexture(), 0);
}

void FrameBuffer::SetDrawBuffers(const std::vector<GLenum>& buffers) { glDrawBuffers(static_cast<GLsizei>(buffers.size()), buffers.data()); }

GLenum FrameBuffer::Status() const {
    Bind(BindingTarget::kFrameBufferTarget);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER);
}

void FrameBuffer::BlitColorAttachment(const FrameBuffer& source, const int source_attachment, const GLuint target_framebuffer, const int target_attachment, const int width,
                                      const int height, const GLenum filter) {
    source.Bind(BindingTarget::kReadFrameBufferTarget);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_framebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(source_attachment));
    const GLenum draw_buffer = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(target_attachment);
    glDrawBuffers(1, &draw_buffer);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, filter);
}

const char* FrameBufferStatusName(const GLenum status) {
    switch (status) {
        case GL_FRAMEBUFFER_COMPLETE:
            return "GL_FRAMEBUFFER_COMPLETE";
        case GL_FRAMEBUFFER_UNDEFINED:
            return "GL_FRAMEBUFFER_UNDEFINED";
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
            return "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT";
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
            return "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT";
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
            return "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER";
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
            return "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER";
        case GL_FRAMEBUFFER_UNSUPPORTED:
            return "GL_FRAMEBUFFER_UNSUPPORTED";
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
            return "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE";
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
            return "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS";
        default:
            return "unknown framebuffer status";
    }
}

}  // namespace vecosim::render
