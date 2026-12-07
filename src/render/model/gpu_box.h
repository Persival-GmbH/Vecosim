// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_GPU_BOX_H_
#define VECOSIM_RENDER_MODEL_GPU_BOX_H_

#include <vector>

#include <glm/glm.hpp>

#include "render/false_color.h"
#include "render/gl/unique_gl_name.h"
#include "render/model/gpu_model.h"
#include "render/model/material_parameters.h"
#include "render/model/model_material_binder.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/// Number of floats per vertex of the unit box: position (3) and normal (3).
inline constexpr int kUnitBoxFloatsPerVertex = 6;

/**
 * @brief Vertex data of a unit cube centered at the origin (edges from -0.5 to 0.5), with flat normals.
 *
 * 36 vertices (two counter-clockwise triangles per face, seen from outside), interleaved position and normal.
 *
 * @return The vertex data.
 */
std::vector<float> UnitBoxVertexData();

/**
 * @brief The material of the default box: the given base color, not metallic, fully rough, double-sided; blended if
 * the color is translucent (see BoxAlphaPass()), opaque otherwise.
 * @param color Linear RGBA base color.
 * @return The material.
 */
MaterialParameters DefaultBoxMaterial(const glm::vec4& color);

/**
 * @brief The pass a box of a color is drawn in.
 * @param color RGBA color of the box.
 * @return AlphaPass::kBlend for a translucent color (alpha below 1), drawn in the transparency pass without casting
 *   shadows; AlphaPass::kOpaque otherwise.
 */
AlphaPass BoxAlphaPass(const glm::vec4& color);

/**
 * @brief The unit box drawn for objects without a 3D model, with the forward PBR shading program, and for translucent
 * boxes such as the detected objects, with the transparency program.
 *
 * Its model matrix contains the translation, rotation and scaling by the object dimension in the
 * OSI world frame. Must be destroyed while its OpenGL context is current.
 */
class GpuBox {
   public:
    /// @brief Uploads the box geometry. Requires a current OpenGL 4.5 context with glad loaded.
    GpuBox();

    /**
     * @brief Draws the box with the current program (forward, transparent or shadow).
     * @param uniforms Uniform locations of the current program.
     * @param model_matrix Transform of the unit box into the world.
     * @param color RGBA base color: linear for a lit box; for an unlit box the display color, which the shaders undo the
     *   final gamma correction for.
     * @param fallbacks Textures standing in for the (absent) material textures.
     * @param false_color The false color mode of the frame; the box is one mesh without material and without
     *   OpenMATERIAL 3D material, with the id offset of an empty model key.
     * @param unlit True to draw the box without lighting and without receiving shadows.
     */
    void Draw(const ProgramUniforms& uniforms, const glm::mat4& model_matrix, const glm::vec4& color, const FallbackTextures& fallbacks,
              FalseColorMode false_color = FalseColorMode::kOff, bool unlit = false) const;

   private:
    UniqueBuffer vertex_buffer_;
    UniqueVertexArray vertex_array_;
    GLsizei vertex_count_ = 0;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_GPU_BOX_H_
