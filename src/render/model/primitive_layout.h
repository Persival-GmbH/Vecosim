// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_PRIMITIVE_LAYOUT_H_
#define VECOSIM_RENDER_MODEL_PRIMITIVE_LAYOUT_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <tiny_gltf.h>

namespace vecosim::render {

/**
 * @brief Vertex attribute location of a glTF attribute in the forward vertex shader.
 * @param attribute_name glTF attribute name, e.g. "POSITION".
 * @return The location (POSITION 0, NORMAL 1, TEXCOORD_0 2, TEXCOORD_1 3, COLOR_0 4, JOINTS_0 5, WEIGHTS_0 6), or no
 *   value for attributes the shader does not use.
 */
std::optional<GLuint> VertexAttributeLocation(const std::string& attribute_name);

/**
 * @brief How one vertex attribute is read from a buffer (arguments of glVertexAttribPointer).
 */
struct VertexAttributeBinding {
    GLuint location = 0;      ///< Attribute location.
    GLint size = 0;           ///< Number of components (1 to 4).
    GLenum type = GL_FLOAT;   ///< Component type.
    bool normalized = false;  ///< True to normalize integer components.
    GLsizei stride = 0;       ///< Byte stride.
    std::size_t offset = 0;   ///< Byte offset in the buffer.
    int buffer = -1;          ///< Index of the glTF buffer.
};

/**
 * @brief Parameters of the draw call of one primitive.
 */
struct PrimitiveDrawCall {
    GLenum mode = GL_TRIANGLES;           ///< Primitive mode.
    bool indexed = false;                 ///< True for glDrawElements, false for glDrawArrays.
    GLsizei count = 0;                    ///< Number of indices or vertices.
    GLenum index_type = GL_UNSIGNED_INT;  ///< Type of the indices.
    std::size_t index_offset = 0;         ///< Byte offset of the first index in the index buffer.
    int index_buffer = -1;                ///< Index of the glTF buffer holding the indices.
};

/**
 * @brief Which optional vertex attributes a primitive provides (uniforms of the forward vertex shader).
 */
struct PrimitiveAttributeFlags {
    bool has_normal = false;        ///< NORMAL present.
    bool has_tex_coords_0 = false;  ///< TEXCOORD_0 present.
    bool has_tex_coords_1 = false;  ///< TEXCOORD_1 present.
    bool has_color_0_vec3 = false;  ///< COLOR_0 present with three components.
    bool has_color_0_vec4 = false;  ///< COLOR_0 present with four components.
    bool has_skin_weights = false;  ///< JOINTS_0 and WEIGHTS_0 present: the primitive can be skinned.
};

/**
 * @brief Checks that an accessor can be read from its buffer without leaving it.
 * @param model The model.
 * @param accessor_index Index of the accessor.
 * @return An error description, or an empty string if the accessor is valid.
 */
std::string ValidateAccessor(const tinygltf::Model& model, int accessor_index);

/**
 * @brief The largest index of an index accessor, read from the buffer data.
 * @param model The model.
 * @param accessor_index Index of the index accessor.
 * @return The largest index, or no value if the accessor is invalid or not an unsigned integer scalar.
 */
std::optional<std::uint32_t> MaximumIndex(const tinygltf::Model& model, int accessor_index);

/**
 * @brief Checks that a primitive can be drawn without reading outside of its buffers: a valid POSITION attribute,
 * used attributes with a glTF vertex component type and at least as many elements as POSITION, unsigned integer
 * indices that all address existing vertices, and a supported mode.
 * @param model The model.
 * @param primitive The primitive.
 * @return An error description, or an empty string if the primitive is valid.
 */
std::string ValidatePrimitive(const tinygltf::Model& model, const tinygltf::Primitive& primitive);

/**
 * @brief The vertex attribute bindings of a primitive. Requires ValidatePrimitive() to have succeeded.
 * @param model The model.
 * @param primitive The primitive.
 * @return The bindings of all attributes the shader uses.
 */
std::vector<VertexAttributeBinding> VertexAttributeBindings(const tinygltf::Model& model, const tinygltf::Primitive& primitive);

/**
 * @brief The draw call of a primitive. Requires ValidatePrimitive() to have succeeded.
 *
 * Indexed primitives draw their index accessor; others draw the vertex count of their POSITION accessor. An undefined
 * mode means triangles.
 *
 * @param model The model.
 * @param primitive The primitive.
 * @return The draw call parameters.
 */
PrimitiveDrawCall DrawCallOf(const tinygltf::Model& model, const tinygltf::Primitive& primitive);

/**
 * @param model The model.
 * @param primitive The primitive.
 * @return The optional attributes the primitive provides.
 */
PrimitiveAttributeFlags AttributeFlagsOf(const tinygltf::Model& model, const tinygltf::Primitive& primitive);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_PRIMITIVE_LAYOUT_H_
