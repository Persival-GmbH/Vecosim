// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADOWS_SHADOW_MAPS_H_
#define VECOSIM_RENDER_SHADOWS_SHADOW_MAPS_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/gl/frame_buffer.h"
#include "render/gl/shader_storage_buffer_object.h"
#include "render/gl/texture.h"
#include "render/gl/uniform_buffer_object.h"
#include "render/shadows/cascaded_shadow_map.h"

namespace vecosim::render {

/// Binding point of the uniform block `LightSpaceMatrices` (one light space matrix per cascade).
inline constexpr GLuint kLightSpaceMatricesBinding = 0;

/// Binding point of the storage block `FloatArrayBuffer` (the cascade splits, `cascade_distances`).
inline constexpr GLuint kCascadeDistancesBinding = 1;

/**
 * @brief The OpenGL resources of the cascaded shadow maps of one quality: a depth texture array with one layer per
 * cascade, its framebuffer, and the buffers the forward shader reads the light space matrices and splits from.
 *
 * Move-only; must be destroyed while the OpenGL context is current.
 */
class ShadowMaps {
   public:
    /**
     * @brief Allocates the shadow maps. Requires a current OpenGL 4.5 context.
     *
     * Fails (with nothing left allocated) if the resolution or the number of layers exceeds the limits of the GPU, an
     * allocation fails (the Ultra quality needs about 3 GB) or the framebuffer is incomplete.
     *
     * @param settings The cascade layout, with 1 to kMaxShadowCascades cascades.
     * @param error Receives a description on failure; may be nullptr.
     * @return The shadow maps, or nullptr on failure.
     */
    static std::unique_ptr<ShadowMaps> Create(const CascadeSettings& settings, std::string* error);

    /// @return The cascade layout.
    [[nodiscard]] const CascadeSettings& Settings() const { return settings_; }

    /**
     * @brief Renders the shadow casters into every cascade.
     *
     * Uploads the light space matrices, then for each cascade attaches its layer, clears it and calls @p draw_casters
     * with depth clamping enabled and front faces culled (against peter panning). Leaves the shadow framebuffer bound,
     * GL_DEPTH_CLAMP disabled and the cull face at GL_BACK; the caller restores the framebuffer and the viewport.
     *
     * @param light_space_matrices One matrix per cascade, see CalculateLightSpaceMatrices().
     * @param draw_casters Draws the shadow casters of one cascade with the shadow program; receives the cascade index
     *   and its light space matrix.
     */
    void Render(const std::vector<glm::mat4>& light_space_matrices, const std::function<void(int cascade, const glm::mat4& light_space_matrix)>& draw_casters) const;

    /**
     * @brief Binds the depth texture array to a texture unit and the matrices and splits to their binding points.
     * @param texture_unit The unit of the shader's `shadow_map` sampler.
     */
    void BindForSampling(GLint texture_unit) const;

   private:
    explicit ShadowMaps(const CascadeSettings& settings);

    CascadeSettings settings_;
    Texture depth_maps_;
    FrameBuffer frame_buffer_;
    UniformBufferObject light_space_matrices_;
    ShaderStorageBufferObject cascade_distances_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADOWS_SHADOW_MAPS_H_
