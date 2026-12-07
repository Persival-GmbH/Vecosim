// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/uniform_buffer_object.h"

namespace vecosim::render {

UniformBufferObject::UniformBufferObject(const GLsizeiptr size, const GLuint binding_point, const GLenum usage)
    : buffer_(CreateBuffer()), binding_point_(binding_point), buffer_size_(size) {
    Bind();
    glBufferData(GL_UNIFORM_BUFFER, size, nullptr, usage);
    BindToBindingPoint();
    Unbind();
}

void UniformBufferObject::Bind() const { glBindBuffer(GL_UNIFORM_BUFFER, buffer_.Get()); }

void UniformBufferObject::BindToBindingPoint() const { glBindBufferBase(GL_UNIFORM_BUFFER, binding_point_, buffer_.Get()); }

void UniformBufferObject::Unbind() { glBindBuffer(GL_UNIFORM_BUFFER, 0); }

void UniformBufferObject::UpdateData(const void* data, const GLsizeiptr size, const GLintptr offset) const {
    Bind();
    glBufferSubData(GL_UNIFORM_BUFFER, offset, size, data);
    Unbind();
}

}  // namespace vecosim::render
