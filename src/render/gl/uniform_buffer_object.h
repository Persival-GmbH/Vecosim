// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_UNIFORM_BUFFER_OBJECT_H_
#define VECOSIM_RENDER_GL_UNIFORM_BUFFER_OBJECT_H_

#include <glad/glad.h>

#include "render/gl/unique_gl_name.h"

namespace vecosim::render {

/**
 * @brief An OpenGL uniform buffer object bound to a fixed binding point.
 *
 * Move-only; the buffer is deleted when the object is destroyed.
 */
class UniformBufferObject {
   public:
    /**
     * @brief Creates the buffer (with undefined content) and binds it to the binding point.
     * @param size Size in bytes.
     * @param binding_point Uniform block binding point.
     * @param usage Usage hint.
     */
    UniformBufferObject(GLsizeiptr size, GLuint binding_point, GLenum usage = GL_DYNAMIC_DRAW);

    /// @brief Binds the buffer to GL_UNIFORM_BUFFER.
    void Bind() const;

    /// @brief Binds the buffer to its binding point again, e.g. after another buffer took it over.
    void BindToBindingPoint() const;

    /// @brief Unbinds any buffer from GL_UNIFORM_BUFFER.
    static void Unbind();

    /**
     * @brief Updates a part of the buffer.
     * @param data Source data.
     * @param size Number of bytes.
     * @param offset Byte offset in the buffer.
     */
    void UpdateData(const void* data, GLsizeiptr size, GLintptr offset = 0) const;

    /// @return Size in bytes.
    [[nodiscard]] GLsizeiptr Size() const { return buffer_size_; }

   private:
    UniqueBuffer buffer_;
    GLuint binding_point_;
    GLsizeiptr buffer_size_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_UNIFORM_BUFFER_OBJECT_H_
