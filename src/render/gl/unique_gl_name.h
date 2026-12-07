// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_UNIQUE_GL_NAME_H_
#define VECOSIM_RENDER_GL_UNIQUE_GL_NAME_H_

#include <utility>

#include <glad/glad.h>

namespace vecosim::render {

/**
 * @brief Owning, move-only handle of one OpenGL object name.
 *
 * The object is deleted with Traits::Delete() when the handle is destroyed or assigned. A name of 0 means "no
 * object" and is never deleted. Like every OpenGL call, destruction requires the context that created the object to
 * be current.
 *
 * @tparam Traits Provides `static void Delete(GLuint name)`.
 */
template <typename Traits>
class UniqueGlName {
   public:
    /// Creates an empty handle.
    UniqueGlName() = default;

    /**
     * @brief Takes ownership of an existing object name.
     * @param name The name; 0 for none.
     */
    explicit UniqueGlName(const GLuint name) : name_(name) {}

    ~UniqueGlName() { Reset(); }

    UniqueGlName(const UniqueGlName&) = delete;
    UniqueGlName& operator=(const UniqueGlName&) = delete;

    /// @brief Moves ownership; the source becomes empty.
    UniqueGlName(UniqueGlName&& other) noexcept : name_(std::exchange(other.name_, 0)) {}

    /// @brief Deletes the owned object and takes over the one of the source, which becomes empty.
    UniqueGlName& operator=(UniqueGlName&& other) noexcept {
        if (this != &other) {
            Reset(std::exchange(other.name_, 0));
        }
        return *this;
    }

    /// @return The owned name, 0 if empty.
    [[nodiscard]] GLuint Get() const { return name_; }

    /**
     * @brief Gives up ownership without deleting the object.
     * @return The name that was owned, 0 if empty.
     */
    [[nodiscard]] GLuint Release() { return std::exchange(name_, 0); }

    /**
     * @brief Deletes the owned object and takes ownership of another one.
     * @param name The new name; 0 for none.
     */
    void Reset(const GLuint name = 0) {
        if (name_ != 0 && name_ != name) {
            Traits::Delete(name_);
        }
        name_ = name;
    }

   private:
    GLuint name_ = 0;
};

/// Deletes buffer objects.
struct BufferTraits {
    /// @param name Name of the buffer to delete.
    static void Delete(GLuint name) { glDeleteBuffers(1, &name); }
};

/// Deletes vertex array objects.
struct VertexArrayTraits {
    /// @param name Name of the vertex array to delete.
    static void Delete(GLuint name) { glDeleteVertexArrays(1, &name); }
};

/// Deletes texture objects.
struct TextureTraits {
    /// @param name Name of the texture to delete.
    static void Delete(GLuint name) { glDeleteTextures(1, &name); }
};

/// Deletes framebuffer objects.
struct FrameBufferTraits {
    /// @param name Name of the framebuffer to delete.
    static void Delete(GLuint name) { glDeleteFramebuffers(1, &name); }
};

/// Owning handle of a buffer object.
using UniqueBuffer = UniqueGlName<BufferTraits>;

/// Owning handle of a vertex array object.
using UniqueVertexArray = UniqueGlName<VertexArrayTraits>;

/// Owning handle of a texture object.
using UniqueTexture = UniqueGlName<TextureTraits>;

/// Owning handle of a framebuffer object.
using UniqueFrameBuffer = UniqueGlName<FrameBufferTraits>;

/// @return A new buffer object.
inline UniqueBuffer CreateBuffer() {
    GLuint name = 0;
    glGenBuffers(1, &name);
    return UniqueBuffer(name);
}

/// @return A new vertex array object.
inline UniqueVertexArray CreateVertexArray() {
    GLuint name = 0;
    glGenVertexArrays(1, &name);
    return UniqueVertexArray(name);
}

/// @return A new texture object (without a target until it is first bound).
inline UniqueTexture CreateTextureName() {
    GLuint name = 0;
    glGenTextures(1, &name);
    return UniqueTexture(name);
}

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_UNIQUE_GL_NAME_H_
