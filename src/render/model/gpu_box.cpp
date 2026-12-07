// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/gpu_box.h"

#include <array>

#include <glm/gtc/type_ptr.hpp>

#include "render/model/draw_state.h"

namespace vecosim::render {

namespace {

struct Face {
    glm::vec3 normal;
    glm::vec3 tangent;    ///< First edge direction.
    glm::vec3 bitangent;  ///< Second edge direction; tangent x bitangent = normal.
};

constexpr GLint kNoOpenMaterialId = -2;

void AppendVertex(std::vector<float>& data, const glm::vec3& position, const glm::vec3& normal) {
    data.insert(data.end(), {position.x, position.y, position.z, normal.x, normal.y, normal.z});
}

}  // namespace

std::vector<float> UnitBoxVertexData() {
    const std::array<Face, 6> faces {{
        {{1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}},
        {{-1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 1.0F, 0.0F}},
        {{0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F, 0.0F}},
        {{0.0F, -1.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}},
        {{0.0F, 0.0F, 1.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}},
        {{0.0F, 0.0F, -1.0F}, {0.0F, 1.0F, 0.0F}, {1.0F, 0.0F, 0.0F}},
    }};
    std::vector<float> data;
    data.reserve(faces.size() * 6 * kUnitBoxFloatsPerVertex);
    for (const auto& face : faces) {
        const glm::vec3 center = 0.5F * face.normal;
        const glm::vec3 u = 0.5F * face.tangent;
        const glm::vec3 v = 0.5F * face.bitangent;
        const std::array<glm::vec3, 4> corners {center - u - v, center + u - v, center + u + v, center - u + v};
        for (const int corner : {0, 1, 2, 0, 2, 3}) {
            AppendVertex(data, corners[static_cast<std::size_t>(corner)], face.normal);
        }
    }
    return data;
}

MaterialParameters DefaultBoxMaterial(const glm::vec4& color) {
    MaterialParameters material;
    material.base_color_factor = color;
    material.metallic_factor = 0.0F;
    material.roughness_factor = 1.0F;
    material.double_sided = true;
    material.alpha_mode = BoxAlphaPass(color) == AlphaPass::kBlend ? AlphaMode::kBlend : AlphaMode::kOpaque;
    return material;
}

AlphaPass BoxAlphaPass(const glm::vec4& color) { return color.a < 1.0F ? AlphaPass::kBlend : AlphaPass::kOpaque; }

GpuBox::GpuBox() : vertex_buffer_(CreateBuffer()), vertex_array_(CreateVertexArray()) {
    const std::vector<float> data = UnitBoxVertexData();
    vertex_count_ = static_cast<GLsizei>(data.size() / kUnitBoxFloatsPerVertex);
    constexpr auto kStride = static_cast<GLsizei>(kUnitBoxFloatsPerVertex * sizeof(float));
    constexpr GLuint kPositionLocation = 0;
    constexpr GLuint kNormalLocation = 1;

    glBindVertexArray(vertex_array_.Get());
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_.Get());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(kPositionLocation);
    glVertexAttribPointer(kPositionLocation, 3, GL_FLOAT, GL_FALSE, kStride, nullptr);
    glEnableVertexAttribArray(kNormalLocation);
    glVertexAttribPointer(kNormalLocation, 3, GL_FLOAT, GL_FALSE, kStride, reinterpret_cast<const void*>(3 * sizeof(float)));  // NOLINT(performance-no-int-to-ptr): buffer offset
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GpuBox::Draw(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const glm::vec4& color, const FallbackTextures& fallbacks, const FalseColorMode false_color,
                  const bool unlit) const {
    glUniformMatrix4fv(uniforms.original_model_matrix, 1, GL_FALSE, glm::value_ptr(model_matrix));
    glUniform2i(uniforms.open_material_global_id, kNoOpenMaterialId, kNoOpenMaterialId);
    glUniform1i(uniforms.is_shadow_receiver, unlit ? 0 : 1);
    glUniform1i(uniforms.lighting_effects_disabled, unlit ? 1 : 0);
    UploadNodeMatrices(uniforms, model_matrix);

    const MaterialParameters material = DefaultBoxMaterial(color);
    ApplyFaceState(model_matrix, material.double_sided);
    ModelMaterialBinder::Bind(material, uniforms, nullptr, fallbacks);
    PrimitiveAttributeFlags flags;
    flags.has_normal = true;
    UploadAttributeFlags(uniforms, flags);
    if (false_color != FalseColorMode::kOff) {
        static const int kIdOffset = FalseColorIdOffset("");
        constexpr int kMesh = 0;
        constexpr int kNoMaterial = -1;
        UploadFalseColorIds(uniforms, GeometryId(kMesh, kIdOffset), MaterialId(kNoMaterial, kIdOffset), MaterialFalseColor {});
    }

    glBindVertexArray(vertex_array_.Get());
    glDrawArrays(GL_TRIANGLES, 0, vertex_count_);
    glBindVertexArray(0);
}

}  // namespace vecosim::render
