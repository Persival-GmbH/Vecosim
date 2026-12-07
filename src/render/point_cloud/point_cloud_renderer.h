// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_RENDERER_H_
#define VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_RENDERER_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/gl/unique_gl_name.h"
#include "render/point_cloud/point_cloud_geometry.h"
#include "render/shader/shader_program.h"
#include "render/weather/atmospheric_haze.h"

namespace vecosim::render {

/**
 * @brief Per-frame values the point clouds are drawn with.
 */
struct PointCloudFrame {
    glm::mat4 view_matrix {1.0F};        ///< World to camera.
    glm::mat4 projection_matrix {1.0F};  ///< Camera to clip space.
    glm::vec3 camera_position {0.0F};    ///< Eye position, for the haze.
    AtmosphericHaze haze;                ///< Haze of the environmental effects.
    bool tone_mapping = false;           ///< The final screen pass tone maps the frame.
    float device_pixel_ratio = 1.0F;     ///< Device pixels per logical pixel, scales the point sizes.
};

/**
 * @brief Draws sensor point clouds as point sprites.
 *
 * Each cloud has its own vertex buffers, which are reused and only grow (PointBufferCapacity()); the positions are
 * uploaded when another position vector is passed for the cloud's place in the list, the values when another value
 * vector is passed (e.g. after the color channel changed). The colors are display colors that appear unchanged on
 * screen: the shader undoes the gamma correction and tone mapping of the final screen pass, and fades the points into
 * the atmospheric haze like transparent surfaces. Points draw into the bound framebuffer with the current depth test
 * and write depth; the caller sets the depth state.
 *
 * Requires a current OpenGL 4.5 Core context for every call, including destruction.
 */
class PointCloudRenderer {
   public:
    /**
     * @brief Compiles the shaders and creates the colormap texture.
     * @param error Receives the reason on failure; may be nullptr.
     * @return The renderer, or nullptr on failure.
     */
    static std::unique_ptr<PointCloudRenderer> Create(std::string* error);

    ~PointCloudRenderer();
    PointCloudRenderer(const PointCloudRenderer&) = delete;
    PointCloudRenderer& operator=(const PointCloudRenderer&) = delete;
    PointCloudRenderer(PointCloudRenderer&&) = delete;
    PointCloudRenderer& operator=(PointCloudRenderer&&) = delete;

    /**
     * @brief Draws the clouds, uploading changed points and values first.
     *
     * Leaves GL_PROGRAM_POINT_SIZE disabled, texture unit 0 active without 2D texture, and no program or vertex array
     * bound. Buffers of places beyond the passed list are released.
     *
     * @param clouds The clouds; their vectors are kept alive until other ones are passed for their place.
     * @param frame The frame values.
     */
    void Draw(const std::vector<PointCloudDrawItem>& clouds, const PointCloudFrame& frame);

   private:
    struct CloudBuffers;

    struct Locations {
        GLint model_matrix = -1;
        GLint point_size = -1;
        GLint coloring = -1;
        GLint shape = -1;
        GLint colormap_scale = -1;
        GLint colormap_offset = -1;
        GLint solid_color = -1;
        GLint tone_mapping_enabled = -1;
        GLint distinct_colors = -1;
    };

    PointCloudRenderer(ShaderProgram program, UniqueTexture colormap);
    static void Upload(const PointCloudDrawItem& cloud, CloudBuffers& buffers);

    ShaderProgram program_;
    UniqueTexture colormap_;
    Locations locations_;
    float minimum_point_size_ = 1.0F;
    float maximum_point_size_ = 1.0F;
    std::vector<std::unique_ptr<CloudBuffers>> buffers_;  ///< By place in the list of clouds.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_RENDERER_H_
