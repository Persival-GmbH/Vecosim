// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/point_cloud/point_cloud_renderer.h"

#include <array>
#include <utility>

#include <glm/gtc/type_ptr.hpp>

#include "render/texture_units.h"
#include "scene/scene_style.h"

namespace vecosim::render {

namespace {

constexpr const char* kVertexShader = "point_cloud.vs.glsl";
constexpr const char* kFragmentShader = "point_cloud.fs.glsl";
constexpr GLuint kPositionBinding = 0;
constexpr GLuint kValueBinding = 1;

UniqueBuffer CreateNamedBuffer() {
    GLuint name = 0;
    glCreateBuffers(1, &name);
    return UniqueBuffer(name);
}

UniqueTexture CreateColormapTexture() {
    using scene::SceneStyle;
    const auto texels = ColormapTexels(SceneStyle::kPointColormap);
    GLuint name = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &name);
    UniqueTexture texture(name);
    constexpr auto kWidth = static_cast<GLsizei>(SceneStyle::kPointColormapSize);
    glTextureStorage2D(name, 1, GL_RGBA8, kWidth, 1);
    glTextureSubImage2D(name, 0, 0, 0, kWidth, 1, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    glTextureParameteri(name, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(name, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(name, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(name, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

}  // namespace

/// The vertex buffers of one cloud.
struct PointCloudRenderer::CloudBuffers {
    UniqueVertexArray vertex_array;
    UniqueBuffer positions = CreateNamedBuffer();
    UniqueBuffer values = CreateNamedBuffer();
    std::size_t capacity = 0;                                          ///< Points both buffers can hold.
    GLsizei point_count = 0;                                           ///< Points of uploaded_positions.
    std::shared_ptr<const std::vector<glm::vec3>> uploaded_positions;  ///< The positions in the buffer.
    std::shared_ptr<const std::vector<float>> uploaded_values;         ///< The values in the buffer.

    CloudBuffers() {
        GLuint name = 0;
        glCreateVertexArrays(1, &name);
        vertex_array.Reset(name);
        glVertexArrayVertexBuffer(name, kPositionBinding, positions.Get(), 0, static_cast<GLsizei>(sizeof(glm::vec3)));
        glVertexArrayAttribFormat(name, 0, 3, GL_FLOAT, GL_FALSE, 0);
        glVertexArrayAttribBinding(name, 0, kPositionBinding);
        glEnableVertexArrayAttrib(name, 0);
        glVertexArrayVertexBuffer(name, kValueBinding, values.Get(), 0, static_cast<GLsizei>(sizeof(float)));
        glVertexArrayAttribFormat(name, 1, 1, GL_FLOAT, GL_FALSE, 0);
        glVertexArrayAttribBinding(name, 1, kValueBinding);
        glEnableVertexArrayAttrib(name, 1);
    }
};

std::unique_ptr<PointCloudRenderer> PointCloudRenderer::Create(std::string* error) {
    auto program = ShaderProgram::FromEmbeddedFiles(kVertexShader, kFragmentShader, error);
    if (!program) {
        return nullptr;
    }
    return std::unique_ptr<PointCloudRenderer>(
        new PointCloudRenderer(std::move(*program), CreateColormapTexture()));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
}

PointCloudRenderer::PointCloudRenderer(ShaderProgram program, UniqueTexture colormap) : program_(std::move(program)), colormap_(std::move(colormap)) {
    locations_.model_matrix = program_.UniformLocation("model_matrix");
    locations_.point_size = program_.UniformLocation("point_size");
    locations_.coloring = program_.UniformLocation("coloring");
    locations_.shape = program_.UniformLocation("shape");
    locations_.colormap_scale = program_.UniformLocation("colormap_scale");
    locations_.colormap_offset = program_.UniformLocation("colormap_offset");
    locations_.solid_color = program_.UniformLocation("solid_color");
    locations_.tone_mapping_enabled = program_.UniformLocation("tone_mapping_enabled");
    locations_.distinct_colors = program_.UniformLocation("distinct_colors");

    // Constant uniforms are program state, so they are set once.
    program_.UseProgram();
    glUniform1i(program_.UniformLocation("colormap"), TextureUnit::kPointColormap);
    const auto& colors = scene::SceneStyle::kDistinctColors;
    glUniform3fv(locations_.distinct_colors, static_cast<GLsizei>(colors.size()), glm::value_ptr(colors.front()));
    glUseProgram(0);

    std::array<GLfloat, 2> range {1.0F, 1.0F};
    glGetFloatv(GL_POINT_SIZE_RANGE, range.data());
    minimum_point_size_ = range[0];
    maximum_point_size_ = range[1];
}

PointCloudRenderer::~PointCloudRenderer() = default;

void PointCloudRenderer::Upload(const PointCloudDrawItem& cloud, CloudBuffers& buffers) {
    if (cloud.positions != buffers.uploaded_positions) {
        const std::size_t count = cloud.positions != nullptr ? cloud.positions->size() : 0;
        const std::size_t capacity = PointBufferCapacity(buffers.capacity, count);
        if (capacity != buffers.capacity) {
            glNamedBufferData(buffers.positions.Get(), static_cast<GLsizeiptr>(capacity * sizeof(glm::vec3)), nullptr, GL_DYNAMIC_DRAW);
            glNamedBufferData(buffers.values.Get(), static_cast<GLsizeiptr>(capacity * sizeof(float)), nullptr, GL_DYNAMIC_DRAW);
            buffers.capacity = capacity;
            buffers.uploaded_values.reset();  // the reallocated buffer holds no values
        }
        if (count > 0) {
            glNamedBufferSubData(buffers.positions.Get(), 0, static_cast<GLsizeiptr>(count * sizeof(glm::vec3)), cloud.positions->data());
        }
        buffers.uploaded_positions = cloud.positions;
        buffers.point_count = static_cast<GLsizei>(count);
    }
    const bool values_match = cloud.values != nullptr && cloud.values->size() == static_cast<std::size_t>(buffers.point_count);
    if (!values_match) {
        buffers.uploaded_values.reset();  // values of another size do not belong to these points
        return;
    }
    if (cloud.values != buffers.uploaded_values && buffers.point_count > 0) {
        glNamedBufferSubData(buffers.values.Get(), 0, static_cast<GLsizeiptr>(cloud.values->size() * sizeof(float)), cloud.values->data());
        buffers.uploaded_values = cloud.values;
    }
}

void PointCloudRenderer::Draw(const std::vector<PointCloudDrawItem>& clouds, const PointCloudFrame& frame) {
    while (buffers_.size() < clouds.size()) {
        buffers_.push_back(std::make_unique<CloudBuffers>());
    }
    buffers_.resize(clouds.size());

    glEnable(GL_PROGRAM_POINT_SIZE);
    program_.UseProgram();
    const ProgramUniforms& uniforms = program_.Uniforms();
    glUniformMatrix4fv(uniforms.view_matrix, 1, GL_FALSE, glm::value_ptr(frame.view_matrix));
    glUniformMatrix4fv(uniforms.proj_matrix, 1, GL_FALSE, glm::value_ptr(frame.projection_matrix));
    glUniform3fv(uniforms.camera_world_position, 1, glm::value_ptr(frame.camera_position));
    glUniform1i(locations_.tone_mapping_enabled, frame.tone_mapping ? 1 : 0);
    SetAtmosphericHazeUniforms(uniforms, frame.haze);
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(TextureUnit::kPointColormap));
    glBindTexture(GL_TEXTURE_2D, colormap_.Get());

    for (std::size_t i = 0; i < clouds.size(); ++i) {
        const PointCloudDrawItem& cloud = clouds[i];
        CloudBuffers& buffers = *buffers_[i];
        Upload(cloud, buffers);
        if (buffers.point_count == 0) {
            continue;
        }
        // Values that do not belong to the points (none, or of another size) cannot be colored by.
        const bool has_values = buffers.uploaded_values != nullptr && buffers.uploaded_values == cloud.values;
        const PointColoring coloring = has_values ? cloud.coloring : PointColoring::kSolid;
        glUniformMatrix4fv(locations_.model_matrix, 1, GL_FALSE, glm::value_ptr(cloud.model_matrix));
        glUniform1f(locations_.point_size, DevicePointSize(cloud.size_pixels, frame.device_pixel_ratio, minimum_point_size_, maximum_point_size_));
        glUniform1i(locations_.coloring, static_cast<GLint>(coloring));
        glUniform1i(locations_.shape, static_cast<GLint>(cloud.shape));
        glUniform1f(locations_.colormap_scale, cloud.colormap_scale);
        glUniform1f(locations_.colormap_offset, cloud.colormap_offset);
        glUniform3fv(locations_.solid_color, 1, glm::value_ptr(cloud.solid_color));
        glBindVertexArray(buffers.vertex_array.Get());
        glDrawArrays(GL_POINTS, 0, buffers.point_count);
    }

    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
    glDisable(GL_PROGRAM_POINT_SIZE);
}

}  // namespace vecosim::render
