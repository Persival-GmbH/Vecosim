// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shadows/shadow_maps.h"

#include <algorithm>
#include <cstddef>

#include <glm/gtc/type_ptr.hpp>

#include "render/gl/gl_errors.h"

namespace vecosim::render {

namespace {

/// Depth offset per unit of depth slope of a shadow caster (glPolygonOffset factor).
constexpr float kShadowSlopeBias = 1.0F;
/// Constant depth offset in units of the smallest resolvable depth difference (glPolygonOffset units).
constexpr float kShadowConstantBias = 1.0F;

void SetError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

Texture::SamplerDesc ShadowMapSampler() {
    Texture::SamplerDesc sampler;
    sampler.min_filter = GL_NEAREST;
    sampler.mag_filter = GL_NEAREST;
    sampler.wrap_s = GL_CLAMP_TO_BORDER;
    sampler.wrap_t = GL_CLAMP_TO_BORDER;
    return sampler;
}

}  // namespace

ShadowMaps::ShadowMaps(const CascadeSettings& settings)
    : settings_(settings),
      depth_maps_(Texture::Type::kTexture2DArray, Texture::Format::kDepth32F, settings.resolution, settings.resolution, ShadowMapSampler(), 1, settings.cascade_count),
      light_space_matrices_(static_cast<GLsizeiptr>(sizeof(glm::mat4) * kMaxShadowCascades), kLightSpaceMatricesBinding) {
    // Outside of the map counts as lit.
    const glm::vec4 border_color {1.0F};
    depth_maps_.Bind();
    glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, glm::value_ptr(border_color));
    depth_maps_.Unbind();

    frame_buffer_.AttachDepthTexture(depth_maps_);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    cascade_distances_.SetData(settings_.cascade_splits);
}

std::unique_ptr<ShadowMaps> ShadowMaps::Create(const CascadeSettings& settings, std::string* error) {
    if (settings.cascade_count < 1 || settings.cascade_count > kMaxShadowCascades || settings.cascade_splits.size() != static_cast<std::size_t>(settings.cascade_count) + 1 ||
        settings.resolution < 1) {
        SetError(error, "invalid shadow cascade layout");
        return nullptr;
    }
    GLint max_size = 0;
    GLint max_layers = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &max_layers);
    if (settings.resolution > max_size || settings.cascade_count > max_layers) {
        SetError(error, "the GPU does not support shadow maps of " + std::to_string(settings.resolution) + "x" + std::to_string(settings.resolution) + " texels with " +
                            std::to_string(settings.cascade_count) + " cascades (limits: " + std::to_string(max_size) + " texels, " + std::to_string(max_layers) +
                            " layers). Choose a lower shadow quality.");
        return nullptr;
    }

    TakeGlErrors();                                              // only report errors of the allocation below
    std::unique_ptr<ShadowMaps> maps(new ShadowMaps(settings));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
    const auto describe = [&settings](const std::string& problem) {
        return problem + " while allocating " + std::to_string(settings.cascade_count) + " shadow maps of " + std::to_string(settings.resolution) + "x" +
               std::to_string(settings.resolution) + " texels. Choose a lower shadow quality.";
    };
    if (const auto gl_errors = TakeGlErrors(); !gl_errors.empty()) {
        SetError(error, describe("OpenGL error " + GlErrorNames(gl_errors)));
        return nullptr;
    }
    if (const GLenum status = maps->frame_buffer_.Status(); status != GL_FRAMEBUFFER_COMPLETE) {
        SetError(error, describe(std::string("incomplete framebuffer (") + FrameBufferStatusName(status) + ")"));
        return nullptr;
    }
    return maps;
}

void ShadowMaps::Render(const std::vector<glm::mat4>& light_space_matrices, const std::function<void(int cascade, const glm::mat4& light_space_matrix)>& draw_casters) const {
    const auto cascades = static_cast<int>(std::min<std::size_t>(light_space_matrices.size(), static_cast<std::size_t>(settings_.cascade_count)));
    if (cascades > 0) {
        light_space_matrices_.UpdateData(light_space_matrices.data(), static_cast<GLsizeiptr>(sizeof(glm::mat4)) * cascades);
    }
    frame_buffer_.Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    glViewport(0, 0, settings_.resolution, settings_.resolution);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glEnable(GL_DEPTH_CLAMP);
    glCullFace(GL_FRONT);  // against peter panning
    // Slope-scaled depth bias against shadow acne. The bias in the shading shader is tuned on top of it; without it,
    // lit surfaces shadow themselves in stripes whose width grows with the texel size of the shadow map.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(kShadowSlopeBias, kShadowConstantBias);
    for (int cascade = 0; cascade < cascades; ++cascade) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth_maps_.GetTexture(), 0, cascade);
        glClear(GL_DEPTH_BUFFER_BIT);
        draw_casters(cascade, light_space_matrices.at(static_cast<std::size_t>(cascade)));
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glCullFace(GL_BACK);
    glDisable(GL_DEPTH_CLAMP);
}

void ShadowMaps::BindForSampling(const GLint texture_unit) const {
    depth_maps_.Bind(static_cast<GLuint>(texture_unit));
    light_space_matrices_.BindToBindingPoint();
    cascade_distances_.BindToBindingPoint(kCascadeDistancesBinding);
}

}  // namespace vecosim::render
