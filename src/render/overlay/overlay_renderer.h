// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_OVERLAY_OVERLAY_RENDERER_H_
#define VECOSIM_RENDER_OVERLAY_OVERLAY_RENDERER_H_

#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/gl/unique_gl_name.h"
#include "render/overlay/overlay_geometry.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/**
 * @brief Draws the unlit scene overlays: flat-colored triangle meshes (lane boundaries) and thick lines (lanes,
 * bounding boxes, information lines), each in a single draw call.
 *
 * The triangle mesh and the lines with a width in meters are uploaded only when a different mesh or list of line sets
 * is passed (they change with the ground truth, not with the camera); the lines with a width in pixels are uploaded on
 * every draw into a dynamic buffer, since their widths in meters follow the camera. Both draw into the currently bound framebuffer with the current depth test, without face
 * culling, and write colors unchanged (no lighting).
 *
 * Requires a current OpenGL 4.5 Core context for every call, including destruction.
 */
class OverlayRenderer {
   public:
    /**
     * @brief Compiles the shaders and creates the buffers.
     * @param error Receives the reason on failure; may be nullptr.
     * @return The renderer, or nullptr on failure.
     */
    static std::unique_ptr<OverlayRenderer> Create(std::string* error);

    ~OverlayRenderer() = default;
    OverlayRenderer(const OverlayRenderer&) = delete;
    OverlayRenderer& operator=(const OverlayRenderer&) = delete;
    OverlayRenderer(OverlayRenderer&&) = delete;
    OverlayRenderer& operator=(OverlayRenderer&&) = delete;

    /**
     * @brief Draws a triangle mesh (three vertices per triangle), uploading it first if it is not the one drawn last.
     * @param mesh The mesh; null or empty draws nothing and releases the uploaded mesh. Kept alive until another mesh is
     *   passed.
     * @param view_matrix World to camera.
     * @param projection_matrix Camera to clip space.
     */
    void DrawFlatMesh(const std::shared_ptr<const std::vector<FlatVertex>>& mesh, const glm::mat4& view_matrix, const glm::mat4& projection_matrix);

    /**
     * @brief Draws thick lines, uploading those with a width in meters only if the line sets are not the ones drawn last.
     * @param line_sets The lines; null draws nothing and releases the uploaded lines. Kept alive until other line sets
     *   are passed.
     * @param view_matrix World to camera.
     * @param projection_matrix Camera to clip space.
     * @param viewport_height Viewport height in pixels, for the widths in pixels.
     */
    void DrawLines(const std::shared_ptr<const std::vector<LineSet>>& line_sets, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, int viewport_height);

   private:
    OverlayRenderer(ShaderProgram flat_program, ShaderProgram line_program);

    ShaderProgram flat_program_;
    ShaderProgram line_program_;
    UniqueBuffer flat_buffer_;
    UniqueVertexArray flat_vertex_array_;
    UniqueBuffer line_buffer_;  ///< Lines with a width in pixels, uploaded every draw.
    UniqueVertexArray line_vertex_array_;
    UniqueBuffer world_line_buffer_;  ///< Lines with a width in meters of uploaded_lines_.
    UniqueVertexArray world_line_vertex_array_;
    std::shared_ptr<const std::vector<FlatVertex>> uploaded_mesh_;  ///< The mesh in flat_buffer_.
    GLsizei flat_vertex_count_ = 0;
    std::shared_ptr<const std::vector<LineSet>> uploaded_lines_;  ///< The line sets whose world-width lines are in world_line_buffer_.
    GLsizei world_line_vertex_count_ = 0;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_OVERLAY_OVERLAY_RENDERER_H_
