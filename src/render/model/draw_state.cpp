// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/draw_state.h"

#include <cstdint>

#include <glm/gtc/type_ptr.hpp>

namespace vecosim::render {

GLenum FrontFaceFor(const glm::mat4& model_matrix) { return glm::determinant(model_matrix) < 0.0F ? GL_CW : GL_CCW; }

glm::mat3 NormalMatrix(const glm::mat4& model_matrix) { return glm::transpose(glm::inverse(glm::mat3(model_matrix))); }

void UploadNodeMatrices(const ProgramUniforms& uniforms, const glm::mat4& model_matrix) {
    glUniform1i(uniforms.use_skinning, 0);
    glUniformMatrix4fv(uniforms.model_matrix, 1, GL_FALSE, glm::value_ptr(model_matrix));
    const glm::mat3 normal_matrix = NormalMatrix(model_matrix);
    glUniformMatrix3fv(uniforms.normal_matrix, 1, GL_FALSE, glm::value_ptr(normal_matrix));
}

void UploadSkinnedMatrices(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const GLint joint_matrix_offset) {
    glUniform1i(uniforms.use_skinning, 1);
    glUniform1i(uniforms.joint_matrix_offset, joint_matrix_offset);
    glUniformMatrix4fv(uniforms.model_matrix, 1, GL_FALSE, glm::value_ptr(model_matrix));
    const glm::mat3 normal_matrix = NormalMatrix(model_matrix);
    glUniformMatrix3fv(uniforms.normal_matrix, 1, GL_FALSE, glm::value_ptr(normal_matrix));
}

void UploadAttributeFlags(const ProgramUniforms& uniforms, const PrimitiveAttributeFlags& flags) {
    glUniform1i(uniforms.has_normal, flags.has_normal ? 1 : 0);
    glUniform1i(uniforms.has_tex_coords_0, flags.has_tex_coords_0 ? 1 : 0);
    glUniform1i(uniforms.has_tex_coords_1, flags.has_tex_coords_1 ? 1 : 0);
    glUniform1i(uniforms.has_color_0_vec3, flags.has_color_0_vec3 ? 1 : 0);
    glUniform1i(uniforms.has_color_0_vec4, flags.has_color_0_vec4 ? 1 : 0);
}

void ApplyFaceState(const glm::mat4& model_matrix, const bool double_sided) {
    glFrontFace(FrontFaceFor(model_matrix));
    if (double_sided) {
        glDisable(GL_CULL_FACE);
    } else {
        glEnable(GL_CULL_FACE);
    }
}

void IssueDrawCall(const PrimitiveDrawCall& draw_call) {
    if (draw_call.indexed) {
        glDrawElements(draw_call.mode, draw_call.count, draw_call.index_type,
                       reinterpret_cast<const void*>(static_cast<std::uintptr_t>(draw_call.index_offset)));  // NOLINT(performance-no-int-to-ptr): buffer offset
    } else {
        glDrawArrays(draw_call.mode, 0, draw_call.count);
    }
}

void IssueInstancedDrawCall(const PrimitiveDrawCall& draw_call, const GLuint first_instance, const GLsizei instance_count) {
    if (draw_call.indexed) {
        glDrawElementsInstancedBaseInstance(draw_call.mode, draw_call.count, draw_call.index_type,
                                            reinterpret_cast<const void*>(static_cast<std::uintptr_t>(draw_call.index_offset)),  // NOLINT(performance-no-int-to-ptr): buffer offset
                                            instance_count, first_instance);
    } else {
        glDrawArraysInstancedBaseInstance(draw_call.mode, 0, draw_call.count, instance_count, first_instance);
    }
}

}  // namespace vecosim::render
