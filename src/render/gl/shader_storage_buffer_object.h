// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_SHADER_STORAGE_BUFFER_OBJECT_H_
#define VECOSIM_RENDER_GL_SHADER_STORAGE_BUFFER_OBJECT_H_

#include <vector>

#include <glad/glad.h>

#include "render/gl/unique_gl_name.h"

namespace vecosim::render {

/**
 * @brief An OpenGL shader storage buffer object (SSBO).
 *
 * Move-only; the buffer is deleted when the object is destroyed.
 */
class ShaderStorageBufferObject {
   public:
    /// @brief Creates an empty buffer. Requires a current OpenGL context.
    ShaderStorageBufferObject();

    /**
     * @brief Replaces the content of the buffer.
     * @tparam T Element type.
     * @param data The elements.
     * @param usage Usage hint.
     */
    template <typename T>
    void SetData(const std::vector<T>& data, GLenum usage = GL_DYNAMIC_DRAW) {
        size_bytes_ = static_cast<GLsizeiptr>(data.size() * sizeof(T));
        Bind();
        glBufferData(GL_SHADER_STORAGE_BUFFER, size_bytes_, data.data(), usage);
        Unbind();
    }

    /**
     * @brief Updates a part of the buffer without reallocating it.
     * @tparam T Element type.
     * @param data The elements.
     * @param offset Byte offset in the buffer.
     */
    template <typename T>
    void UpdateData(const std::vector<T>& data, GLintptr offset = 0) const {
        Bind();
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, offset, static_cast<GLsizeiptr>(data.size() * sizeof(T)), data.data());
        Unbind();
    }

    /**
     * @brief Binds the buffer to a shader storage binding point.
     * @param binding_point The binding point.
     */
    void BindToBindingPoint(GLuint binding_point) const;

    /// @brief Binds the buffer to GL_SHADER_STORAGE_BUFFER.
    void Bind() const;

    /// @brief Unbinds any buffer from GL_SHADER_STORAGE_BUFFER.
    static void Unbind();

    /// @return Size of the content in bytes.
    [[nodiscard]] GLsizeiptr Size() const { return size_bytes_; }

   private:
    UniqueBuffer buffer_;
    GLsizeiptr size_bytes_ = 0;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_SHADER_STORAGE_BUFFER_OBJECT_H_
