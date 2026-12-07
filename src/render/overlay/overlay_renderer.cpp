// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/overlay/overlay_renderer.h"

#include <cstddef>
#include <utility>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include "render/shader/shader_library.h"

namespace vecosim::render {

namespace {

constexpr const char* kFlatVertexShader = "flat_color.vs.glsl";
constexpr const char* kFlatFragmentShader = "flat_color.fs.glsl";
constexpr const char* kLineVertexShader = "geometry_expanded_line.vs.glsl";
constexpr const char* kLineGeometryShader = "geometry_expanded_line.gs.glsl";
constexpr const char* kLineFragmentShader = "geometry_expanded_line.fs.glsl";

const void* Offset(const std::size_t bytes) { return reinterpret_cast<const void*>(bytes); }  // NOLINT(performance-no-int-to-ptr): buffer offset

void SetFloatAttribute(const GLuint location, const GLint components, const GLsizei stride, const std::size_t offset) {
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, stride, Offset(offset));
}

void SetMatrices(const ShaderProgram& program, const glm::mat4& view_matrix, const glm::mat4& projection_matrix) {
    glUniformMatrix4fv(program.Uniforms().view_matrix, 1, GL_FALSE, glm::value_ptr(view_matrix));
    glUniformMatrix4fv(program.Uniforms().proj_matrix, 1, GL_FALSE, glm::value_ptr(projection_matrix));
}

}  // namespace

std::unique_ptr<OverlayRenderer> OverlayRenderer::Create(std::string* error) {
    auto flat_program = ShaderProgram::FromEmbeddedFiles(kFlatVertexShader, kFlatFragmentShader, error);
    if (!flat_program) {
        return nullptr;
    }
    const char* line_vertex = EmbeddedShaderSource(kLineVertexShader);
    const char* line_geometry = EmbeddedShaderSource(kLineGeometryShader);
    const char* line_fragment = EmbeddedShaderSource(kLineFragmentShader);
    if (line_vertex == nullptr || line_geometry == nullptr || line_fragment == nullptr) {
        if (error != nullptr) {
            *error = "the embedded thick line shaders are missing";
        }
        return nullptr;
    }
    auto line_program = ShaderProgram::Create(line_vertex, line_fragment, line_geometry, EmbeddedShaderFiles(), error);
    if (!line_program) {
        if (error != nullptr) {
            *error = std::string(kLineGeometryShader) + ": " + *error;
        }
        return nullptr;
    }
    return std::unique_ptr<OverlayRenderer>(
        new OverlayRenderer(std::move(*flat_program), std::move(*line_program)));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
}

OverlayRenderer::OverlayRenderer(ShaderProgram flat_program, ShaderProgram line_program)
    : flat_program_(std::move(flat_program)),
      line_program_(std::move(line_program)),
      flat_buffer_(CreateBuffer()),
      flat_vertex_array_(CreateVertexArray()),
      line_buffer_(CreateBuffer()),
      line_vertex_array_(CreateVertexArray()),
      world_line_buffer_(CreateBuffer()),
      world_line_vertex_array_(CreateVertexArray()) {
    constexpr auto kFlatStride = static_cast<GLsizei>(sizeof(FlatVertex));
    glBindVertexArray(flat_vertex_array_.Get());
    glBindBuffer(GL_ARRAY_BUFFER, flat_buffer_.Get());
    SetFloatAttribute(0, 3, kFlatStride, offsetof(FlatVertex, position));
    SetFloatAttribute(1, 3, kFlatStride, offsetof(FlatVertex, color));

    constexpr auto kLineStride = static_cast<GLsizei>(sizeof(LineVertex));
    for (const auto& [vertex_array, buffer] :
         {std::pair<GLuint, GLuint> {line_vertex_array_.Get(), line_buffer_.Get()}, {world_line_vertex_array_.Get(), world_line_buffer_.Get()}}) {
        glBindVertexArray(vertex_array);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        SetFloatAttribute(0, 3, kLineStride, offsetof(LineVertex, position));
        SetFloatAttribute(1, 1, kLineStride, offsetof(LineVertex, half_width));
        SetFloatAttribute(2, 4, kLineStride, offsetof(LineVertex, color));
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void OverlayRenderer::DrawFlatMesh(const std::shared_ptr<const std::vector<FlatVertex>>& mesh, const glm::mat4& view_matrix, const glm::mat4& projection_matrix) {
    if (mesh == nullptr || mesh->empty()) {
        if (uploaded_mesh_ != nullptr) {
            // Releases the GPU copy and the mesh, e.g. while the lane boundaries are switched off.
            glBindBuffer(GL_ARRAY_BUFFER, flat_buffer_.Get());
            glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            uploaded_mesh_.reset();
            flat_vertex_count_ = 0;
        }
        return;
    }
    if (mesh != uploaded_mesh_) {
        glBindBuffer(GL_ARRAY_BUFFER, flat_buffer_.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh->size() * sizeof(FlatVertex)), mesh->data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        uploaded_mesh_ = mesh;
        flat_vertex_count_ = static_cast<GLsizei>(mesh->size());
    }
    flat_program_.UseProgram();
    SetMatrices(flat_program_, view_matrix, projection_matrix);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(flat_vertex_array_.Get());
    glDrawArrays(GL_TRIANGLES, 0, flat_vertex_count_);
    glBindVertexArray(0);
}

void OverlayRenderer::DrawLines(const std::shared_ptr<const std::vector<LineSet>>& line_sets, const glm::mat4& view_matrix, const glm::mat4& projection_matrix,
                                const int viewport_height) {
    if (line_sets != uploaded_lines_) {
        // The widths in meters do not depend on the camera; the matrices are not used for them.
        const std::vector<LineVertex> world_lines =
            line_sets != nullptr ? BuildLineVertices(*line_sets, view_matrix, projection_matrix, viewport_height, LineWidthKind::kWorldWidth) : std::vector<LineVertex> {};
        glBindBuffer(GL_ARRAY_BUFFER, world_line_buffer_.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(world_lines.size() * sizeof(LineVertex)), world_lines.empty() ? nullptr : world_lines.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        uploaded_lines_ = line_sets;
        world_line_vertex_count_ = static_cast<GLsizei>(world_lines.size());
    }
    const std::vector<LineVertex> screen_lines =
        line_sets != nullptr ? BuildLineVertices(*line_sets, view_matrix, projection_matrix, viewport_height, LineWidthKind::kScreenWidth) : std::vector<LineVertex> {};
    if (world_line_vertex_count_ < 2 && screen_lines.size() < 2) {
        return;
    }
    line_program_.UseProgram();
    SetMatrices(line_program_, view_matrix, projection_matrix);
    // The cuboids the geometry shader emits do not have a consistent winding.
    glDisable(GL_CULL_FACE);
    if (world_line_vertex_count_ >= 2) {
        glBindVertexArray(world_line_vertex_array_.Get());
        glDrawArrays(GL_LINES, 0, world_line_vertex_count_);
    }
    if (screen_lines.size() >= 2) {
        glBindBuffer(GL_ARRAY_BUFFER, line_buffer_.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(screen_lines.size() * sizeof(LineVertex)), screen_lines.data(), GL_STREAM_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindVertexArray(line_vertex_array_.Get());
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(screen_lines.size()));
    }
    glBindVertexArray(0);
}

}  // namespace vecosim::render
