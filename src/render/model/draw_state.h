// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_DRAW_STATE_H_
#define VECOSIM_RENDER_MODEL_DRAW_STATE_H_

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/model/primitive_layout.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief The winding order of front faces under a transform.
 *
 * A transform with a negative determinant mirrors the geometry, which turns counter-clockwise triangles clockwise.
 *
 * @param model_matrix The transform.
 * @return GL_CW for mirroring transforms, GL_CCW otherwise.
 */
GLenum FrontFaceFor(const glm::mat4& model_matrix);

/**
 * @param model_matrix A model matrix.
 * @return The matrix transforming normals: the inverse transpose of its upper 3x3 part.
 */
glm::mat3 NormalMatrix(const glm::mat4& model_matrix);

/**
 * @brief Uploads model_matrix, normal_matrix and disables skinning.
 * @param uniforms Uniform locations of the current program.
 * @param model_matrix Transform from the primitive's coordinates to world coordinates.
 */
void UploadNodeMatrices(const ProgramUniforms& uniforms, const glm::mat4& model_matrix);

/**
 * @brief Uploads model_matrix and normal_matrix and enables skinning with the joint matrices from an offset on.
 * @param uniforms Uniform locations of the current (non-instanced) program.
 * @param model_matrix Transform from the model's glTF frame to world coordinates; the joint matrices are applied first.
 * @param joint_matrix_offset Index of the skin's first joint matrix in the bound joint matrix buffer.
 */
void UploadSkinnedMatrices(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, GLint joint_matrix_offset);

/**
 * @brief Uploads the flags telling the vertex shader which optional attributes exist.
 * @param uniforms Uniform locations of the current program.
 * @param flags The flags.
 */
void UploadAttributeFlags(const ProgramUniforms& uniforms, const PrimitiveAttributeFlags& flags);

/**
 * @brief Sets the front face winding for the transform and enables back-face culling unless double-sided.
 * @param model_matrix The transform of the primitive.
 * @param double_sided True to draw both faces.
 */
void ApplyFaceState(const glm::mat4& model_matrix, bool double_sided);

/**
 * @brief Issues the draw call of a primitive whose vertex array is bound.
 * @param draw_call The parameters.
 */
void IssueDrawCall(const PrimitiveDrawCall& draw_call);

/**
 * @brief Issues an instanced draw call of a primitive whose vertex array (with instance attributes) is bound.
 * @param draw_call The parameters.
 * @param first_instance Index of the first instance in the instance attribute buffers (base instance).
 * @param instance_count Number of instances to draw.
 */
void IssueInstancedDrawCall(const PrimitiveDrawCall& draw_call, GLuint first_instance, GLsizei instance_count);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_DRAW_STATE_H_
