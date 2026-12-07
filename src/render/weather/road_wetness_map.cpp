// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/weather/road_wetness_map.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace vecosim::render {

namespace {

constexpr const char* kVertexShader = "flat_color.vs.glsl";
constexpr const char* kFragmentShader = "flat_color.fs.glsl";
constexpr GLsizei kLevels = 2;

UniqueFrameBuffer CreateLayerFrameBuffer(const GLuint texture, const GLint layer) {
    GLuint name = 0;
    glGenFramebuffers(1, &name);
    UniqueFrameBuffer framebuffer(name);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.Get());
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    return framebuffer;
}

}  // namespace

glm::mat4 RoadWetnessMapLevel::Projection() const {
    return glm::ortho(center.x - half_extent, center.x + half_extent, center.y - half_extent, center.y + half_extent, -1.0F, 1.0F);
}

glm::vec4 RoadWetnessMapLevel::ShaderParameters() const { return {center.x, center.y, half_extent > 0.0F ? 0.5F / half_extent : 0.0F, 0.0F}; }

RoadWetnessMapLevel PlaceRoadWetnessMapLevel(const glm::vec2& focus, const float half_extent, const int resolution) {
    const float texel = 2.0F * half_extent / static_cast<float>(resolution);
    RoadWetnessMapLevel level;
    level.half_extent = half_extent;
    if (texel > 0.0F && std::isfinite(focus.x) && std::isfinite(focus.y)) {
        level.center = glm::vec2(std::round(focus.x / texel) * texel, std::round(focus.y / texel) * texel);
    }
    return level;
}

RoadWetnessMap::RoadWetnessMap(ShaderProgram program, UniqueTexture texture, std::array<UniqueFrameBuffer, 2> framebuffers, UniqueBuffer buffer, UniqueVertexArray vertex_array)
    : program_(std::move(program)), texture_(std::move(texture)), framebuffers_(std::move(framebuffers)), buffer_(std::move(buffer)), vertex_array_(std::move(vertex_array)) {}

std::unique_ptr<RoadWetnessMap> RoadWetnessMap::Create(std::string* error) {
    auto program = ShaderProgram::FromEmbeddedFiles(kVertexShader, kFragmentShader, error);
    if (!program) {
        return nullptr;
    }
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture.Get());
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, kRoadWetnessMapResolution, kRoadWetnessMapResolution, kLevels);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    std::array<UniqueFrameBuffer, 2> framebuffers {CreateLayerFrameBuffer(texture.Get(), 0), CreateLayerFrameBuffer(texture.Get(), 1)};
    for (const auto& framebuffer : framebuffers) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.Get());
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (error != nullptr) {
                *error = "the framebuffer of the road wetness map is incomplete";
            }
            return nullptr;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    UniqueBuffer buffer = CreateBuffer();
    UniqueVertexArray vertex_array = CreateVertexArray();
    constexpr auto kStride = static_cast<GLsizei>(sizeof(FlatVertex));
    glBindVertexArray(vertex_array.Get());
    glBindBuffer(GL_ARRAY_BUFFER, buffer.Get());
    glEnableVertexAttribArray(0);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, performance-no-int-to-ptr): OpenGL takes buffer offsets as pointers
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(offsetof(FlatVertex, position))));
    glEnableVertexAttribArray(1);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast, performance-no-int-to-ptr): OpenGL takes buffer offsets as pointers
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(offsetof(FlatVertex, color))));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): private constructor
    return std::unique_ptr<RoadWetnessMap>(new RoadWetnessMap(std::move(*program), std::move(texture), std::move(framebuffers), std::move(buffer), std::move(vertex_array)));
}

void RoadWetnessMap::Update(const std::shared_ptr<const std::vector<FlatVertex>>& triangles, const glm::vec2& focus) {
    if (triangles == nullptr || triangles->empty()) {
        return;
    }
    if (triangles != uploaded_) {
        glBindBuffer(GL_ARRAY_BUFFER, buffer_.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(triangles->size() * sizeof(FlatVertex)), triangles->data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        uploaded_ = triangles;
        vertex_count_ = static_cast<GLsizei>(triangles->size());
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);  // the wetter of overlapping lanes wins
    glBlendFunc(GL_ONE, GL_ONE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, kRoadWetnessMapResolution, kRoadWetnessMapResolution);
    program_.UseProgram();
    const glm::mat4 identity(1.0F);
    glUniformMatrix4fv(program_.Uniforms().view_matrix, 1, GL_FALSE, glm::value_ptr(identity));
    glBindVertexArray(vertex_array_.Get());
    constexpr std::array<GLfloat, 4> kDry {0.0F, 0.0F, 0.0F, 0.0F};
    for (std::size_t level = 0; level < levels_.size(); ++level) {
        levels_.at(level) = PlaceRoadWetnessMapLevel(focus, kRoadWetnessMapHalfExtents.at(level));
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_.at(level).Get());
        glClearBufferfv(GL_COLOR, 0, kDry.data());
        const glm::mat4 projection = levels_.at(level).Projection();
        glUniformMatrix4fv(program_.Uniforms().proj_matrix, 1, GL_FALSE, glm::value_ptr(projection));
        glDrawArrays(GL_TRIANGLES, 0, vertex_count_);
    }
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ZERO);
    glDisable(GL_BLEND);
}

}  // namespace vecosim::render
