// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_environment.h"

#include <array>
#include <utility>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include "render/environment_map/sky_paths.h"
#include "render/gl/frame_buffer.h"
#include "render/gl/gl_errors.h"

namespace vecosim::render {

namespace {

void SetError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

/// Positions of a cube around the origin, two triangles per face; the winding does not matter (no face culling).
constexpr std::array<float, 108> kCubePositions {
    -1.0F, -1.0F, -1.0F, 1.0F,  1.0F,  -1.0F, 1.0F,  -1.0F, -1.0F, 1.0F,  1.0F,  -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, 1.0F,  -1.0F,  // back
    -1.0F, -1.0F, 1.0F,  1.0F,  -1.0F, 1.0F,  1.0F,  1.0F,  1.0F,  1.0F,  1.0F,  1.0F,  -1.0F, 1.0F,  1.0F,  -1.0F, -1.0F, 1.0F,   // front
    -1.0F, 1.0F,  1.0F,  -1.0F, 1.0F,  -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, 1.0F,  -1.0F, 1.0F,  1.0F,   // left
    1.0F,  1.0F,  1.0F,  1.0F,  -1.0F, -1.0F, 1.0F,  1.0F,  -1.0F, 1.0F,  -1.0F, -1.0F, 1.0F,  1.0F,  1.0F,  1.0F,  -1.0F, 1.0F,   // right
    -1.0F, -1.0F, -1.0F, 1.0F,  -1.0F, -1.0F, 1.0F,  -1.0F, 1.0F,  1.0F,  -1.0F, 1.0F,  -1.0F, -1.0F, 1.0F,  -1.0F, -1.0F, -1.0F,  // bottom
    -1.0F, 1.0F,  -1.0F, 1.0F,  1.0F,  1.0F,  1.0F,  1.0F,  -1.0F, 1.0F,  1.0F,  1.0F,  -1.0F, 1.0F,  -1.0F, -1.0F, 1.0F,  1.0F,   // top
};
constexpr GLsizei kCubeVertices = 36;

}  // namespace

SkyEnvironment::SkyEnvironment(UniqueTexture irradiance_map, UniqueTexture prefilter_map) : irradiance_map_(std::move(irradiance_map)), prefilter_map_(std::move(prefilter_map)) {}

std::unique_ptr<SkyEnvironment> SkyEnvironment::Upload(const SkyImages& images, const std::filesystem::path& sky_directory, std::string* error) {
    TakeGlErrors();  // only report errors of the uploads below
    UniqueTexture irradiance_map = UploadCubeMap(images.irradiance, false);
    UniqueTexture prefilter_map = UploadCubeMap(images.specular, true);
    if (const auto gl_errors = TakeGlErrors(); !gl_errors.empty()) {
        SetError(error, "uploading the sky cube maps of \"" + sky_directory.string() + "\" failed with OpenGL error " + GlErrorNames(gl_errors));
        return nullptr;
    }
    return std::unique_ptr<SkyEnvironment>(
        new SkyEnvironment(std::move(irradiance_map), std::move(prefilter_map)));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
}

UniqueTexture UploadCubeMap(const CubeMapImage& image, const bool mipmapped) {
    GLint previous_alignment = 4;
    GLint previous_row_length = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previous_alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &previous_row_length);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture.Get());
    for (int level = 0; level < image.Levels(); ++level) {
        const int size = image.LevelSize(level);
        for (int face = 0; face < kCubeMapFaces; ++face) {
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), level, GL_RGBA16F, size, size, 0, GL_RGBA, GL_HALF_FLOAT, image.FaceData(level, face));
        }
    }
    // The OpenGL default of 1000 makes a texture with fewer stored levels incomplete.
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, image.Levels() - 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, mipmapped ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    glPixelStorei(GL_UNPACK_ALIGNMENT, previous_alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, previous_row_length);
    return texture;
}

UniqueTexture GenerateBrdfLut(const ShaderProgram& brdf_program, const std::function<void()>& draw_quad, std::string* error) {
    UniqueTexture lut = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D, lut.Get());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, kBrdfLutSize, kBrdfLutSize, 0, GL_RG, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    const FrameBuffer frame_buffer;
    frame_buffer.Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lut.Get(), 0);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    if (const GLenum status = frame_buffer.Status(); status != GL_FRAMEBUFFER_COMPLETE) {
        SetError(error, std::string("the BRDF lookup table framebuffer is incomplete (") + FrameBufferStatusName(status) + ")");
        return {};
    }
    glViewport(0, 0, kBrdfLutSize, kBrdfLutSize);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    brdf_program.UseProgram();
    draw_quad();
    glUseProgram(0);
    return lut;
}

SkyBox::SkyBox() : vertex_buffer_(CreateBuffer()), vertex_array_(CreateVertexArray()) {
    glBindVertexArray(vertex_array_.Get());
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_.Get());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(kCubePositions)), kCubePositions.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(3 * sizeof(float)), nullptr);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void SkyBox::Draw(const ShaderProgram& program, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, const GLuint environment_map, const GLint texture_unit) const {
    glDisable(GL_CULL_FACE);
    glDepthFunc(GL_LEQUAL);
    program.UseProgram();
    glUniformMatrix4fv(program.UniformLocation("projection"), 1, GL_FALSE, glm::value_ptr(projection_matrix));
    glUniformMatrix4fv(program.UniformLocation("view"), 1, GL_FALSE, glm::value_ptr(view_matrix));
    glUniform1i(program.UniformLocation("environment_map"), texture_unit);
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(texture_unit));
    glBindTexture(GL_TEXTURE_CUBE_MAP, environment_map);
    glBindVertexArray(vertex_array_.Get());
    glDrawArrays(GL_TRIANGLES, 0, kCubeVertices);
    glBindVertexArray(0);
    glDepthFunc(GL_LESS);
}

}  // namespace vecosim::render
