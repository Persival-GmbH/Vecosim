// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_FORWARD_PASS_RESOURCES_H_
#define VECOSIM_RENDER_FORWARD_PASS_RESOURCES_H_

#include <cstddef>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/gl/shader_storage_buffer_object.h"
#include "render/gl/texture.h"
#include "render/gl/uniform_buffer_object.h"
#include "render/gl/unique_gl_name.h"
#include "render/model/model_material_binder.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief Fixed resources the forward shading program and the screen pass need besides the models.
 *
 * The forward shaders always declare the samplers and buffer blocks of image-based lighting, shadows, skinning and
 * false colors, also while these features are switched off by uniforms or unavailable (no sky loaded, shadows off).
 * Drivers (notably Mesa) validate them on every draw call: each sampler needs a texture of its own type on its own unit,
 * and the shadow uniform block (binding 0) and storage block (binding 1) need buffers. This class provides neutral
 * stand-ins for all of them and the tile textures of the OpenMATERIAL 3D colorings; the SceneRenderer binds the real sky and shadow resources over them when they are
 * used. The joint matrix buffer holds the joint matrices of all skinned models of a frame (SetJointMatrices()).
 *
 * Move-only; must be destroyed while the OpenGL context is current.
 */
class ForwardPassResources {
   public:
    /// @brief Creates the resources. Requires a current OpenGL 4.5 context.
    ForwardPassResources();

    /**
     * @brief Points the samplers of a forward shading program at their units (TextureUnit). Requires the program to
     * be current; sampler assignments are stored in the program.
     * @param uniforms Uniform locations of the program.
     */
    static void AssignSamplerUnits(const ProgramUniforms& uniforms);

    /**
     * @brief Binds the stand-ins (image-based lighting, shadows, skinning, false colors) and the stand-in shadow buffers
     * to their units and binding points.
     */
    void BindFrameResources() const;

    /**
     * @brief Replaces the contents of the joint matrix buffer that BindFrameResources() binds for skinning.
     * @param matrices The joint matrices of all skinned models of the frame; an empty list keeps one identity matrix.
     *   Nothing is uploaded while the buffer holds only the identity and no joints are passed; the storage grows when
     *   needed and is reused otherwise.
     */
    void SetJointMatrices(const std::vector<glm::mat4>& matrices);

    /// @return The neutral material textures.
    [[nodiscard]] FallbackTextures MaterialFallbacks() const { return {white_.Get(), black_.Get()}; }

    /// @return A 1x1 integer texture for the material id sampler of the screen pass.
    [[nodiscard]] GLuint IntegerTexture() const { return integer_.Get(); }

    /// @brief Draws a full-screen quad (two triangles, positions at location 0, UVs at location 1).
    void DrawScreenQuad() const;

   private:
    UniqueTexture white_;
    UniqueTexture black_;
    UniqueTexture white_cube_;
    UniqueTexture dry_road_;                       ///< Stand-in of the road wetness map.
    UniqueTexture missing_open_material_tiles_;    ///< Red and black tiles of materials without OpenMATERIAL 3D material.
    UniqueTexture corrupted_open_material_tiles_;  ///< Orange and black tiles of materials with an invalid one.
    UniqueTexture integer_;
    Texture shadow_map_;
    UniqueBuffer joint_matrices_buffer_;
    std::size_t joint_matrices_capacity_ = 1;  ///< Matrices the joint buffer's storage holds.
    bool joint_matrices_are_identity_ = true;  ///< The joint buffer holds only the identity stand-in.
    UniqueTexture joint_matrices_;
    UniformBufferObject light_space_matrices_;
    ShaderStorageBufferObject cascade_distances_;
    UniqueBuffer quad_buffer_;
    UniqueVertexArray quad_array_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_FORWARD_PASS_RESOURCES_H_
