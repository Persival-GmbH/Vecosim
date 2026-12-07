// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/shader_storage_buffer_object.h"

namespace vecosim::render {

ShaderStorageBufferObject::ShaderStorageBufferObject() : buffer_(CreateBuffer()) {}

void ShaderStorageBufferObject::Bind() const { glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer_.Get()); }

void ShaderStorageBufferObject::Unbind() { glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0); }

void ShaderStorageBufferObject::BindToBindingPoint(const GLuint binding_point) const { glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding_point, buffer_.Get()); }

}  // namespace vecosim::render
