// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_ENVIRONMENT_H_
#define VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_ENVIRONMENT_H_

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/environment_map/cube_map_image.h"
#include "render/environment_map/sky_image_reader.h"
#include "render/gl/unique_gl_name.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief The image-based lighting cube maps of one sky: the diffuse irradiance and the GGX pre-filtered specular
 * radiance, whose mip level 0 is also drawn as the sky background.
 *
 * Move-only; must be destroyed while the OpenGL context is current.
 */
class SkyEnvironment {
   public:
    /**
     * @brief Uploads the images of a sky, read by ReadSkyImages(). Requires a current OpenGL 4.5 context.
     * @param images The decoded cube maps.
     * @param sky_directory The directory the images were read from, for the error message.
     * @param error Receives the reason if the upload fails; may be nullptr.
     * @return The sky, or nullptr on failure (nothing is left allocated).
     */
    static std::unique_ptr<SkyEnvironment> Upload(const SkyImages& images, const std::filesystem::path& sky_directory, std::string* error);

    /// @return The irradiance cube map texture.
    [[nodiscard]] GLuint IrradianceMap() const { return irradiance_map_.Get(); }

    /// @return The specular pre-filtered cube map texture.
    [[nodiscard]] GLuint PrefilterMap() const { return prefilter_map_.Get(); }

   private:
    SkyEnvironment(UniqueTexture irradiance_map, UniqueTexture prefilter_map);

    UniqueTexture irradiance_map_;
    UniqueTexture prefilter_map_;
};

/**
 * @brief Uploads a cube map image into a new texture with all its mip levels (GL_RGBA16F).
 *
 * GL_TEXTURE_MAX_LEVEL is set to the stored levels, so that a texture with fewer levels than a full chain is complete.
 * Requires a current OpenGL context; leaves no cube map bound.
 *
 * @param image The image.
 * @param mipmapped True to filter with GL_LINEAR_MIPMAP_LINEAR (specular), false for GL_LINEAR (irradiance).
 * @return The texture.
 */
UniqueTexture UploadCubeMap(const CubeMapImage& image, bool mipmapped);

/// Edge length of the BRDF lookup table in texels.
inline constexpr int kBrdfLutSize = 1024;

/**
 * @brief Generates the split-sum BRDF lookup table (scale and bias of F0 over n.v and roughness) on the GPU.
 *
 * Renders a full-screen quad with the BRDF integration program into a kBrdfLutSize x kBrdfLutSize GL_RG16F texture.
 * Requires a current OpenGL context. Changes the framebuffer, viewport and program bindings; the caller restores them.
 *
 * @param brdf_program The program built from brdf.vs.glsl and brdf.fs.glsl.
 * @param draw_quad Draws a full-screen quad (positions at location 0, UVs at location 1).
 * @param error Receives a description if the framebuffer is incomplete; may be nullptr.
 * @return The lookup table, or an empty name on failure.
 */
UniqueTexture GenerateBrdfLut(const ShaderProgram& brdf_program, const std::function<void()>& draw_quad, std::string* error);

/**
 * @brief Draws a sky cube map as the background, behind everything else (depth 1, GL_LEQUAL).
 *
 * Move-only; must be destroyed while the OpenGL context is current.
 */
class SkyBox {
   public:
    /// @brief Uploads the cube geometry. Requires a current OpenGL context.
    SkyBox();

    /**
     * @brief Draws the sky into the bound framebuffer, where the depth buffer is still at its clear value.
     *
     * Disables face culling, uses GL_LEQUAL while drawing and restores GL_LESS afterwards; the program stays bound.
     *
     * @param program The program built from cube_map.vs.glsl and cube_map.fs.glsl.
     * @param view_matrix World to camera (OSI world frame); only its rotation is used.
     * @param projection_matrix Camera to clip space.
     * @param environment_map The cube map to draw (the specular pre-filtered map, sampled at level 0).
     * @param texture_unit Texture unit to bind the cube map to.
     */
    void Draw(const ShaderProgram& program, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, GLuint environment_map, GLint texture_unit) const;

   private:
    UniqueBuffer vertex_buffer_;
    UniqueVertexArray vertex_array_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_ENVIRONMENT_H_
