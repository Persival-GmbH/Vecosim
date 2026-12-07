// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/forward_pass_resources.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "render/false_color.h"
#include "render/shadows/shadow_maps.h"
#include "render/texture_units.h"
#include "scene/scene_style.h"

namespace vecosim::render {

namespace {

constexpr int kCubeFaces = 6;

UniqueTexture CreateColorTexture(const std::array<std::uint8_t, 4>& rgba) {
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D, texture.Get());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

/// A tile texture of the OpenMATERIAL 3D colorings: repeated, mipmapped two-color checkers.
UniqueTexture CreateTileTexture(const glm::vec3& signal_color) {
    constexpr int kSize = kOpenMaterialTileTextureSize;
    const std::vector<std::uint8_t> image = TwoColorCheckerImage(kSize, kSize, scene::SceneStyle::kOpenMaterialTileDark, signal_color);
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D, texture.Get());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);  // RGB rows of 56 pixels are not 4-byte aligned in general
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, kSize, kSize, 0, GL_RGB, GL_UNSIGNED_BYTE, image.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

UniqueTexture CreateWhiteCubeMap() {
    constexpr std::array<std::uint8_t, 4> kWhite {255, 255, 255, 255};
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture.Get());
    for (int face = 0; face < kCubeFaces; ++face) {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kWhite.data());
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return texture;
}

/// A 1 by 1 texture array of one black layer: a dry road, the stand-in for the road wetness map.
UniqueTexture CreateDryRoadTexture() {
    constexpr std::array<std::uint8_t, 4> kDry {0, 0, 0, 0};
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture.Get());
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kDry.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    return texture;
}

UniqueTexture CreateIntegerTexture() {
    constexpr std::array<GLint, 2> kNoMaterial {-1, -1};
    UniqueTexture texture = CreateTextureName();
    glBindTexture(GL_TEXTURE_2D, texture.Get());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32I, 1, 1, 0, GL_RG_INTEGER, GL_INT, kNoMaterial.data());
    // Integer textures are incomplete with linear filtering.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

Texture::SamplerDesc ShadowMapSampler() {
    Texture::SamplerDesc sampler;
    sampler.min_filter = GL_NEAREST;
    sampler.mag_filter = GL_NEAREST;
    sampler.wrap_s = GL_CLAMP_TO_BORDER;
    sampler.wrap_t = GL_CLAMP_TO_BORDER;
    return sampler;
}

void BindTexture(const GLint unit, const GLenum target, const GLuint texture) {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(target, texture);
}

}  // namespace

ForwardPassResources::ForwardPassResources()
    : white_(CreateColorTexture({255, 255, 255, 255})),
      black_(CreateColorTexture({0, 0, 0, 255})),
      white_cube_(CreateWhiteCubeMap()),
      dry_road_(CreateDryRoadTexture()),
      missing_open_material_tiles_(CreateTileTexture(scene::SceneStyle::kOpenMaterialMissingTile)),
      corrupted_open_material_tiles_(CreateTileTexture(scene::SceneStyle::kOpenMaterialCorruptedTile)),
      integer_(CreateIntegerTexture()),
      shadow_map_(Texture::Type::kTexture2DArray, Texture::Format::kDepth32F, 1, 1, ShadowMapSampler(), 1, 1),
      joint_matrices_buffer_(CreateBuffer()),
      joint_matrices_(CreateTextureName()),
      light_space_matrices_(static_cast<GLsizeiptr>(sizeof(glm::mat4) * kMaxShadowCascades), kLightSpaceMatricesBinding) {
    // One identity joint matrix as the skinning stand-in (four RGBA32F texels).
    const glm::mat4 identity(1.0F);
    glBindBuffer(GL_TEXTURE_BUFFER, joint_matrices_buffer_.Get());
    glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(sizeof(glm::mat4)), glm::value_ptr(identity), GL_STATIC_DRAW);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    glBindTexture(GL_TEXTURE_BUFFER, joint_matrices_.Get());
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, joint_matrices_buffer_.Get());
    glBindTexture(GL_TEXTURE_BUFFER, 0);

    // Two cascade splits, so that cascade_distances.length() is valid in the shader; unused while shadows are off.
    cascade_distances_.SetData(std::vector<float> {0.0F, 1.0F});

    // Full-screen quad: position (x, y, z) and UV.
    constexpr std::array<float, 30> kQuad {
        -1.0F, -1.0F, 0.0F, 0.0F, 0.0F,  // bottom left
        1.0F,  -1.0F, 0.0F, 1.0F, 0.0F,  // bottom right
        1.0F,  1.0F,  0.0F, 1.0F, 1.0F,  // top right
        1.0F,  1.0F,  0.0F, 1.0F, 1.0F,  // top right
        -1.0F, 1.0F,  0.0F, 0.0F, 1.0F,  // top left
        -1.0F, -1.0F, 0.0F, 0.0F, 0.0F,  // bottom left
    };
    constexpr auto kStride = static_cast<GLsizei>(5 * sizeof(float));
    quad_buffer_ = CreateBuffer();
    quad_array_ = CreateVertexArray();
    glBindVertexArray(quad_array_.Get());
    glBindBuffer(GL_ARRAY_BUFFER, quad_buffer_.Get());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(kQuad)), kQuad.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kStride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<const void*>(3 * sizeof(float)));  // NOLINT(performance-no-int-to-ptr): buffer offset
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void ForwardPassResources::AssignSamplerUnits(const ProgramUniforms& uniforms) {
    glUniform1i(uniforms.u_base_color_texture, TextureUnit::kBaseColor);
    glUniform1i(uniforms.u_metallic_roughness_texture, TextureUnit::kMetallicRoughness);
    glUniform1i(uniforms.u_emissive_texture, TextureUnit::kEmissive);
    glUniform1i(uniforms.u_occlusion_texture, TextureUnit::kOcclusion);
    glUniform1i(uniforms.missing_open_material_texture, TextureUnit::kMissingOpenMaterial);
    glUniform1i(uniforms.missing_open_material_file_texture, TextureUnit::kMissingOpenMaterialFile);
    glUniform1i(uniforms.irradiance_map, TextureUnit::kIrradianceMap);
    glUniform1i(uniforms.prefilter_map, TextureUnit::kPrefilterMap);
    glUniform1i(uniforms.brdf_lut_texture, TextureUnit::kBrdfLut);
    glUniform1i(uniforms.specular_sampler, TextureUnit::kSpecular);
    glUniform1i(uniforms.specular_color_sampler, TextureUnit::kSpecularColor);
    glUniform1i(uniforms.u_normal_texture, TextureUnit::kNormal);
    glUniform1i(uniforms.shadow_map, TextureUnit::kShadowMap);
    glUniform1i(uniforms.joint_matrices_sampler, TextureUnit::kJointMatrices);
    glUniform1i(uniforms.clearcoat_sampler, TextureUnit::kClearcoat);
    glUniform1i(uniforms.clearcoat_roughness_sampler, TextureUnit::kClearcoatRoughness);
    glUniform1i(uniforms.road_wetness_map, TextureUnit::kRoadWetness);
}

void ForwardPassResources::BindFrameResources() const {
    BindTexture(TextureUnit::kMissingOpenMaterial, GL_TEXTURE_2D, missing_open_material_tiles_.Get());
    BindTexture(TextureUnit::kMissingOpenMaterialFile, GL_TEXTURE_2D, corrupted_open_material_tiles_.Get());
    BindTexture(TextureUnit::kIrradianceMap, GL_TEXTURE_CUBE_MAP, white_cube_.Get());
    BindTexture(TextureUnit::kPrefilterMap, GL_TEXTURE_CUBE_MAP, white_cube_.Get());
    BindTexture(TextureUnit::kBrdfLut, GL_TEXTURE_2D, white_.Get());
    shadow_map_.Bind(TextureUnit::kShadowMap);
    BindTexture(TextureUnit::kRoadWetness, GL_TEXTURE_2D_ARRAY, dry_road_.Get());
    BindTexture(TextureUnit::kJointMatrices, GL_TEXTURE_BUFFER, joint_matrices_.Get());
    light_space_matrices_.BindToBindingPoint();
    cascade_distances_.BindToBindingPoint(kCascadeDistancesBinding);
}

void ForwardPassResources::SetJointMatrices(const std::vector<glm::mat4>& matrices) {
    const bool identity_only = matrices.size() <= 1 && (matrices.empty() || matrices.front() == glm::mat4(1.0F));
    if (identity_only && joint_matrices_are_identity_) {
        return;  // e.g. a frame without skinned models: the buffer already holds the stand-in
    }
    const glm::mat4 identity(1.0F);
    const void* data = matrices.empty() ? static_cast<const void*>(glm::value_ptr(identity)) : static_cast<const void*>(matrices.data());
    const std::size_t count = std::max<std::size_t>(matrices.size(), 1);
    const auto bytes = static_cast<GLsizeiptr>(sizeof(glm::mat4) * count);
    glBindBuffer(GL_TEXTURE_BUFFER, joint_matrices_buffer_.Get());
    if (count <= joint_matrices_capacity_) {
        glBufferSubData(GL_TEXTURE_BUFFER, 0, bytes, data);
    } else {
        glBufferData(GL_TEXTURE_BUFFER, bytes, data, GL_DYNAMIC_DRAW);
        joint_matrices_capacity_ = count;
    }
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    joint_matrices_are_identity_ = identity_only;
}

void ForwardPassResources::DrawScreenQuad() const {
    constexpr GLsizei kQuadVertices = 6;
    glBindVertexArray(quad_array_.Get());
    glDrawArrays(GL_TRIANGLES, 0, kQuadVertices);
    glBindVertexArray(0);
}

}  // namespace vecosim::render
