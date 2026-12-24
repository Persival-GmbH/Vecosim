// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_GPU_MODEL_H_
#define VECOSIM_RENDER_MODEL_GPU_MODEL_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <tiny_gltf.h>

#include "render/culling/frustum.h"
#include "render/culling/object_cull.h"
#include "render/false_color.h"
#include "render/gl/unique_gl_name.h"
#include "render/model/gltf_buffers_generator.h"
#include "render/model/mesh_instancing.h"
#include "render/model/model_material_binder.h"
#include "render/model/model_pose.h"
#include "render/model/node_transforms.h"
#include "render/shader/shader_program.h"
#include "render/textures/model_textures.h"

namespace vecosim::render {

/**
 * @brief The animation state of one draw of a GpuModel, prepared once per frame.
 */
struct DrawPose {
    /// Transforms of the animated mesh nodes relative to the model root (see GpuModel::PoseAnimatedNodes()), or nullptr
    /// to draw them in the transforms of the file.
    const std::vector<glm::mat4>* animated_node_matrices = nullptr;

    /// Index of the model's first joint matrix in the bound joint matrix buffer, or -1 to draw skinned meshes without
    /// skinning.
    int joint_offset = -1;
};

/// Which primitives a draw call covers, by the alpha mode of their material.
enum class AlphaPass : std::uint8_t {
    kOpaque,  ///< OPAQUE and MASK primitives (solid pass and shadow pass).
    kBlend    ///< BLEND primitives (transparency pass).
};

/**
 * @brief The OpenGL resources of one glTF model and the code to draw it with the forward shading programs.
 *
 * Created on the thread that owns the OpenGL context, from a model loaded on the CPU. Holds vertex and index buffers,
 * one vertex array per primitive, the extracted materials and the model's textures. Its textures start empty: upload
 * them with Textures()->UploadAll() or queue them in a MultipleModelsTexturesLoader (SceneRenderer::QueueTextureUpload);
 * until then, materials use neutral fallback textures.
 *
 * Draws the default scene of the model (else its first scene), with node transforms, per-primitive materials, all
 * alpha modes (OPAQUE and MASK in the solid pass, BLEND in the transparency pass), double-sided materials and mirrored
 * transforms. Meshes referenced by several nodes (e.g. the trees of an environment) are drawn with instancing: one
 * instanced draw call per primitive and run of visible instance clusters; all other nodes are drawn one by one
 * and culled by their bounding boxes.
 *
 * Animation: nodes passed as animatable to Create() can be moved per draw (see ModelPose and DrawPose); the
 * mesh nodes at and below them are never instanced, and they are not culled per node (only with the whole model).
 * Skinned meshes are never instanced either. With joint matrices in the DrawPose they are deformed by the joints of
 * their skin and placed with the model matrix (glTF ignores the transform of a skinned mesh's node); they are not
 * culled per node, because their bounds depend on the pose. Without joint matrices they are drawn undeformed in the
 * transform of their node.
 *
 * Must be destroyed while its OpenGL context is current (it deletes buffers, vertex arrays and textures). A
 * QOpenGLWidget can destroy its context (e.g. when it is reparented): destroy all GpuModels before that, e.g. in a slot
 * connected to QOpenGLContext::aboutToBeDestroyed with the context made current, and recreate them in initializeGL().
 * Texture upload failures are listed in Textures()->Warnings() once the uploads are done.
 */
class GpuModel {
   public:
    /**
     * @brief Creates the OpenGL resources. Requires a current OpenGL 4.5 context with glad loaded.
     * @param model The CPU model; must not be null. Kept alive by the GpuModel (textures are uploaded from it later).
     * @param uploader Creates the textures; nullptr for OpenGL.
     * @param animatable_nodes Indices of the nodes whose transforms a ModelPose may override.
     * @param compressed_images Block-compressed texture of each image of the model, or null; see ModelTextures.
     * @return The GPU model. Primitives that cannot be drawn are skipped and listed in Warnings().
     */
    static std::unique_ptr<GpuModel> Create(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader = nullptr,
                                            const std::vector<int>& animatable_nodes = {}, std::shared_ptr<const texture::CompressedImages> compressed_images = nullptr);

    ~GpuModel() = default;
    GpuModel(const GpuModel&) = delete;
    GpuModel& operator=(const GpuModel&) = delete;
    GpuModel(GpuModel&&) = delete;
    GpuModel& operator=(GpuModel&&) = delete;

    /**
     * @brief Draws the nodes that are not instanced, with the current (non-instanced forward, transparent or shadow)
     * program. Called by the SceneRenderer.
     * @param uniforms Uniform locations of the current program.
     * @param model_matrix Transform from glTF model coordinates to world coordinates, see GltfObjectModelMatrix().
     * @param fallbacks Textures used for missing material textures.
     * @param pass The primitives to draw.
     * @param model_frustum The frustum of the pass in model coordinates (e.g. built from projection * view *
     *   model_matrix) to skip invisible nodes, or nullptr to draw all of them.
     * @param pose The animation state of this draw, or nullptr to draw the model as stored in the file.
     * @param false_color The false color mode of the frame. In a false color mode, all nodes are drawn one by
     *   one (also the instanced ones, see InstancingEnabled()), BLEND primitives are drawn with the kOpaque pass and
     *   none with kBlend, and each primitive gets its geometry and material id and OpenMATERIAL 3D information (see
     *   SetFalseColors()).
     */
    void Draw(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, AlphaPass pass, const Frustum* model_frustum = nullptr,
              const DrawPose* pose = nullptr, FalseColorMode false_color = FalseColorMode::kOff) const;

    /**
     * @brief Sets the id offset and the OpenMATERIAL 3D information of the materials for the false color modes.
     * Without it, the ids start at 1 and all materials count as missing.
     * @param colors The false color data of the model.
     */
    void SetFalseColors(ModelFalseColors colors) { false_colors_ = std::move(colors); }

    /**
     * @brief Computes the transforms of the animated mesh nodes for a pose, for DrawPose::animated_node_matrices.
     * @param pose The pose.
     * @return One transform (node to model root) per animated mesh node; empty if the model has none.
     */
    [[nodiscard]] std::vector<glm::mat4> PoseAnimatedNodes(const ModelPose& pose) const;

    /// @return True if some mesh nodes can be moved by a ModelPose.
    [[nodiscard]] bool HasAnimatedNodes() const { return !animated_mesh_nodes_.empty(); }

    /// @return Number of joints of all skins, i.e. of the joint matrices a ModelPose needs to apply the skins.
    [[nodiscard]] std::size_t JointCount() const { return skin_joint_offsets_.back(); }

    /**
     * @brief Draws the instanced meshes with the current instanced program (built with USE_INSTANCING).
     * @param uniforms Uniform locations of the current program.
     * @param model_matrix Transform from glTF model coordinates to world coordinates.
     * @param fallbacks Textures used for missing material textures.
     * @param pass The primitives to draw.
     * @param model_frustum The frustum of the pass in model coordinates to skip invisible instance clusters, or
     *   nullptr to draw all instances.
     */
    void DrawInstanced(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, AlphaPass pass,
                       const Frustum* model_frustum = nullptr) const;

    /**
     * @brief Draws the model without lighting and shadows: the material base color is the final color, e.g. for the
     * coordinate system axes. Off by default.
     * @param unlit True to draw unlit.
     */
    void SetUnlit(bool unlit) { unlit_ = unlit; }

    /// @return True if some meshes are drawn with DrawInstanced().
    [[nodiscard]] bool HasInstancedMeshes() const { return !instanced_meshes_.empty(); }

    /// @return True if some drawable primitives have the alpha mode BLEND.
    [[nodiscard]] bool HasBlendPrimitives() const { return has_blend_primitives_; }

    /// @return The bounding box of all nodes in model (glTF) coordinates, or no value if it is unknown.
    [[nodiscard]] const std::optional<Aabb>& Bounds() const { return plan_.model_bounds; }

    /// @return The textures of the model, for uploading.
    [[nodiscard]] const std::shared_ptr<ModelTextures>& Textures() const { return textures_; }

    /// @return Messages about parts of the model that cannot be drawn (e.g. invalid accessors).
    [[nodiscard]] const std::vector<std::string>& Warnings() const { return warnings_; }

    /// @return True if at least one primitive can be drawn.
    [[nodiscard]] bool HasDrawablePrimitives() const;

    /// @return The CPU model.
    [[nodiscard]] const std::shared_ptr<const tinygltf::Model>& Model() const { return model_; }

   private:
    /// The instance buffer of one instanced mesh, attached to the vertex arrays of its primitives.
    struct InstancedMesh {
        int mesh = -1;
        UniqueBuffer instance_buffer;
    };

    GpuModel(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader, const std::vector<int>& animatable_nodes,
             std::shared_ptr<const texture::CompressedImages> compressed_images);

    void CreateInstanceBuffers();
    [[nodiscard]] bool BindPrimitive(const ProgramUniforms& uniforms, const GpuPrimitive& primitive, const glm::mat4& face_matrix, const FallbackTextures& fallbacks,
                                     AlphaPass pass, bool blend_as_opaque = false) const;
    void DrawNode(const ProgramUniforms& uniforms, std::size_t node_index, const glm::mat4& model_matrix, const FallbackTextures& fallbacks, AlphaPass pass,
                  const Frustum* model_frustum, const DrawPose* pose, FalseColorMode false_color) const;
    [[nodiscard]] const glm::mat4& ModelFromNode(std::size_t node_index, const DrawPose* pose) const;
    [[nodiscard]] int SkinJointOffset(const MeshNodeInstance& node, const DrawPose* pose) const;

    std::shared_ptr<const tinygltf::Model> model_;
    std::vector<std::string> warnings_;
    GltfBuffers buffers_;
    std::vector<MeshNodeInstance> mesh_nodes_;
    ModelMaterialBinder materials_;
    std::shared_ptr<ModelTextures> textures_;
    MeshDrawPlan plan_;
    std::vector<std::size_t> animated_mesh_nodes_;  ///< Indices into mesh_nodes_ of the animated nodes, ascending.
    std::vector<std::size_t> skin_joint_offsets_;   ///< See SkinJointOffsets().
    std::vector<InstancedMesh> instanced_meshes_;
    bool has_blend_primitives_ = false;
    bool unlit_ = false;             ///< Drawn without lighting and shadows, see SetUnlit().
    ModelFalseColors false_colors_;  ///< See SetFalseColors().
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_GPU_MODEL_H_
