// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/gpu_model.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "render/model/draw_state.h"

namespace vecosim::render {

namespace {

constexpr GLint kNoOpenMaterialId = -2;

/// Attribute location of the first column of the instance transform (forward.vs.glsl, USE_INSTANCING).
constexpr GLuint kInstanceMatrixLocation = 8;
constexpr GLuint kMatrixColumns = 4;

/// Turns a transform into one with a negative determinant, for the winding of mirrored instance groups.
const glm::mat4 kMirror = glm::scale(glm::mat4(1.0F), glm::vec3(-1.0F, 1.0F, 1.0F));

bool InPass(const AlphaMode mode, const AlphaPass pass) { return (mode == AlphaMode::kBlend) == (pass == AlphaPass::kBlend); }

/// Per node index: true for the nodes a ModelPose may override; invalid indices are ignored.
std::vector<bool> AnimatableNodeFlags(const tinygltf::Model& model, const std::vector<int>& animatable_nodes) {
    std::vector<bool> flags(model.nodes.size(), false);
    for (const int node : animatable_nodes) {
        if (node >= 0 && static_cast<std::size_t>(node) < flags.size()) {
            flags[static_cast<std::size_t>(node)] = true;
        }
    }
    return flags;
}

bool AnyBlendPrimitive(const GltfBuffers& buffers, const ModelMaterialBinder& materials) {
    return std::any_of(buffers.primitives.begin(), buffers.primitives.end(), [&materials](const GpuPrimitive& primitive) {
        return primitive.vertex_array.Get() != 0 && materials.Parameters(primitive.material).alpha_mode == AlphaMode::kBlend;
    });
}

void PrepareDraw(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const bool unlit) {
    glUniformMatrix4fv(uniforms.original_model_matrix, 1, GL_FALSE, glm::value_ptr(model_matrix));
    glUniform2i(uniforms.open_material_global_id, kNoOpenMaterialId, kNoOpenMaterialId);
    glUniform1i(uniforms.is_shadow_receiver, unlit ? 0 : 1);
    glUniform1i(uniforms.lighting_effects_disabled, unlit ? 1 : 0);
}

}  // namespace

GpuModel::GpuModel(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader, const std::vector<int>& animatable_nodes,
                   std::shared_ptr<const texture::CompressedImages> compressed_images)
    : model_(std::move(model)),
      buffers_(GltfBuffersGenerator::BuildBufferAndArrayObjects(*model_, &warnings_)),
      mesh_nodes_(CollectMeshNodes(*model_, AnimatableNodeFlags(*model_, animatable_nodes))),
      materials_(*model_),
      textures_(std::make_shared<ModelTextures>(model_, uploader != nullptr ? std::move(uploader) : std::make_shared<GlTextureUploader>(), std::move(compressed_images))),
      plan_(PlanMeshDraws(*model_, mesh_nodes_)),
      skin_joint_offsets_(SkinJointOffsets(*model_)),
      has_blend_primitives_(AnyBlendPrimitive(buffers_, materials_)) {
    for (std::size_t i = 0; i < mesh_nodes_.size(); ++i) {
        if (mesh_nodes_[i].animated) {
            animated_mesh_nodes_.push_back(i);
        }
    }
    CreateInstanceBuffers();
}

std::unique_ptr<GpuModel> GpuModel::Create(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader, const std::vector<int>& animatable_nodes,
                                           std::shared_ptr<const texture::CompressedImages> compressed_images) {
    if (model == nullptr) {
        return nullptr;
    }
    return std::unique_ptr<GpuModel>(
        new GpuModel(std::move(model), std::move(uploader), animatable_nodes, std::move(compressed_images)));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
}

std::vector<glm::mat4> GpuModel::PoseAnimatedNodes(const ModelPose& pose) const {
    std::vector<glm::mat4> matrices;
    matrices.reserve(animated_mesh_nodes_.size());
    for (const std::size_t index : animated_mesh_nodes_) {
        matrices.push_back(PosedModelFromNode(*model_, mesh_nodes_[index].path, pose.node_overrides));
    }
    return matrices;
}

const glm::mat4& GpuModel::ModelFromNode(const std::size_t node_index, const DrawPose* pose) const {
    const MeshNodeInstance& node = mesh_nodes_[node_index];
    if (!node.animated || pose == nullptr || pose->animated_node_matrices == nullptr || pose->animated_node_matrices->size() != animated_mesh_nodes_.size()) {
        return node.model_from_node;
    }
    const auto slot = std::lower_bound(animated_mesh_nodes_.begin(), animated_mesh_nodes_.end(), node_index);
    return (*pose->animated_node_matrices)[static_cast<std::size_t>(slot - animated_mesh_nodes_.begin())];
}

int GpuModel::SkinJointOffset(const MeshNodeInstance& node, const DrawPose* pose) const {
    if (!node.skinned || pose == nullptr || pose->joint_offset < 0) {
        return -1;
    }
    const int skin = model_->nodes[static_cast<std::size_t>(node.node)].skin;
    if (skin < 0 || static_cast<std::size_t>(skin) + 1 >= skin_joint_offsets_.size()) {
        return -1;
    }
    return pose->joint_offset + static_cast<int>(skin_joint_offsets_[static_cast<std::size_t>(skin)]);
}

void GpuModel::CreateInstanceBuffers() {
    constexpr auto kColumnBytes = static_cast<GLsizei>(sizeof(glm::vec4));
    constexpr auto kMatrixBytes = static_cast<GLsizei>(sizeof(glm::mat4));
    for (const auto& group : plan_.instance_groups) {
        if (!instanced_meshes_.empty() && instanced_meshes_.back().mesh == group.mesh) {
            continue;  // the groups of one mesh are consecutive and share one buffer
        }
        std::vector<glm::mat4> transforms;
        for (const auto& member : plan_.instance_groups) {
            if (member.mesh == group.mesh) {
                transforms.insert(transforms.end(), member.transforms.begin(), member.transforms.end());
            }
        }
        InstancedMesh instanced;
        instanced.mesh = group.mesh;
        instanced.instance_buffer = CreateBuffer();
        glBindBuffer(GL_ARRAY_BUFFER, instanced.instance_buffer.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(transforms.size() * sizeof(glm::mat4)), transforms.data(), GL_STATIC_DRAW);
        const auto& range = buffers_.mesh_to_primitives.at(static_cast<std::size_t>(group.mesh));
        for (std::size_t i = range.begin; i < range.begin + range.count; ++i) {
            const GLuint vertex_array = buffers_.primitives[i].vertex_array.Get();
            if (vertex_array == 0) {
                continue;
            }
            glBindVertexArray(vertex_array);
            for (GLuint column = 0; column < kMatrixColumns; ++column) {
                glEnableVertexAttribArray(kInstanceMatrixLocation + column);
                glVertexAttribPointer(kInstanceMatrixLocation + column, 4, GL_FLOAT, GL_FALSE, kMatrixBytes,
                                      reinterpret_cast<const void*>(static_cast<std::uintptr_t>(column * kColumnBytes)));  // NOLINT(performance-no-int-to-ptr): buffer offset
                glVertexAttribDivisor(kInstanceMatrixLocation + column, 1);
            }
        }
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        instanced_meshes_.push_back(std::move(instanced));
    }
}

bool GpuModel::HasDrawablePrimitives() const {
    const bool has_primitive = std::any_of(buffers_.primitives.begin(), buffers_.primitives.end(), [](const GpuPrimitive& primitive) { return primitive.vertex_array.Get() != 0; });
    return has_primitive && !mesh_nodes_.empty();
}

void GpuModel::Draw(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, const AlphaPass pass, const Frustum* model_frustum,
                    const DrawPose* pose, const FalseColorMode false_color) const {
    if (pass == AlphaPass::kBlend && (!has_blend_primitives_ || false_color != FalseColorMode::kOff)) {
        return;
    }
    PrepareDraw(uniforms, model_matrix, unlit_);
    if (false_color == FalseColorMode::kOff) {
        for (const std::size_t node_index : plan_.single_nodes) {
            DrawNode(uniforms, node_index, model_matrix, fallbacks, pass, model_frustum, pose, false_color);
        }
    } else {
        // The false colors place their tiles with the node transforms: every node is drawn one by one.
        for (std::size_t node_index = 0; node_index < mesh_nodes_.size(); ++node_index) {
            DrawNode(uniforms, node_index, model_matrix, fallbacks, pass, model_frustum, pose, false_color);
        }
    }
    glBindVertexArray(0);
}

void GpuModel::DrawNode(const ProgramUniforms& uniforms, const std::size_t node_index, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, const AlphaPass pass,
                        const Frustum* model_frustum, const DrawPose* pose, const FalseColorMode false_color) const {
    const auto& node = mesh_nodes_[node_index];
    const int joint_offset = SkinJointOffset(node, pose);
    // The bounds of skinned and animated nodes depend on the pose; they are only culled with the whole model.
    if (joint_offset < 0 && !node.animated && model_frustum != nullptr && IsCulled(*model_frustum, plan_.node_bounds[node_index], true)) {
        return;
    }
    const glm::mat4 node_matrix = model_matrix * ModelFromNode(node_index, pose);
    if (glm::determinant(node_matrix) == 0.0F) {
        return;  // degenerate (e.g. zero scale): nothing visible, and the normal matrix would not exist
    }
    if (joint_offset < 0) {
        UploadNodeMatrices(uniforms, node_matrix);
    }
    const bool false_colors = false_color != FalseColorMode::kOff;
    const auto& range = buffers_.mesh_to_primitives[static_cast<std::size_t>(node.mesh)];
    for (std::size_t i = range.begin; i < range.begin + range.count; ++i) {
        const GpuPrimitive& primitive = buffers_.primitives[i];
        const bool skinned = joint_offset >= 0 && primitive.flags.has_skin_weights;
        if (!BindPrimitive(uniforms, primitive, skinned ? model_matrix : node_matrix, fallbacks, pass, false_colors)) {
            continue;
        }
        if (false_colors) {
            UploadFalseColorIds(uniforms, GeometryId(node.mesh, false_colors_.id_offset), MaterialId(primitive.material, false_colors_.id_offset),
                                false_colors_.For(primitive.material));
        }
        if (joint_offset >= 0) {
            // Primitives of a skinned mesh without joints and weights stay in the node's transform.
            if (skinned) {
                UploadSkinnedMatrices(uniforms, model_matrix, joint_offset);
            } else {
                UploadNodeMatrices(uniforms, node_matrix);
            }
        }
        IssueDrawCall(primitive.draw_call);
    }
}

void GpuModel::DrawInstanced(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, const AlphaPass pass,
                             const Frustum* model_frustum) const {
    if (instanced_meshes_.empty() || (pass == AlphaPass::kBlend && !has_blend_primitives_)) {
        return;
    }
    PrepareDraw(uniforms, model_matrix, unlit_);
    glUniform1i(uniforms.use_skinning, 0);
    glUniformMatrix4fv(uniforms.model_matrix, 1, GL_FALSE, glm::value_ptr(model_matrix));
    for (const auto& group : plan_.instance_groups) {
        std::vector<InstanceRange> ranges;
        if (model_frustum != nullptr) {
            ranges = VisibleInstanceRanges(group.clusters, *model_frustum);
        } else if (!group.transforms.empty()) {
            ranges.push_back({0, static_cast<std::uint32_t>(group.transforms.size())});
        }
        if (ranges.empty()) {
            continue;
        }
        const glm::mat4 face_matrix = group.mirrored ? model_matrix * kMirror : model_matrix;
        const auto& range = buffers_.mesh_to_primitives[static_cast<std::size_t>(group.mesh)];
        for (std::size_t i = range.begin; i < range.begin + range.count; ++i) {
            const GpuPrimitive& primitive = buffers_.primitives[i];
            if (!BindPrimitive(uniforms, primitive, face_matrix, fallbacks, pass)) {
                continue;
            }
            for (const auto& instances : ranges) {
                IssueInstancedDrawCall(primitive.draw_call, group.buffer_offset + instances.first_instance, static_cast<GLsizei>(instances.instance_count));
            }
        }
    }
    glBindVertexArray(0);
}

bool GpuModel::BindPrimitive(const ProgramUniforms& uniforms, const GpuPrimitive& primitive, const glm::mat4& face_matrix, const FallbackTextures& fallbacks, const AlphaPass pass,
                             const bool blend_as_opaque) const {
    if (primitive.vertex_array.Get() == 0) {
        return false;
    }
    const MaterialParameters& material = materials_.Parameters(primitive.material);
    const bool drawn_in_pass = InPass(material.alpha_mode, pass) || (blend_as_opaque && pass == AlphaPass::kOpaque);
    if (!drawn_in_pass) {
        return false;
    }
    ApplyFaceState(face_matrix, material.double_sided);
    const ModelTextures& textures = *textures_;
    ModelMaterialBinder::Bind(material, uniforms, [&textures](const int image_source) { return textures.TextureForImage(image_source); }, fallbacks);
    UploadAttributeFlags(uniforms, primitive.flags);
    glBindVertexArray(primitive.vertex_array.Get());
    return true;
}

}  // namespace vecosim::render
