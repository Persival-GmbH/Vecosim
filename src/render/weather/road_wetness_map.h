// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_WEATHER_ROAD_WETNESS_MAP_H_
#define VECOSIM_RENDER_WEATHER_ROAD_WETNESS_MAP_H_

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/gl/unique_gl_name.h"
#include "render/overlay/overlay_geometry.h"
#include "render/shader/shader_program.h"

namespace vecosim::render {

/// Texels per side of each level of the wetness map.
inline constexpr int kRoadWetnessMapResolution = 1024;
/// Half extents of the two levels in meters: a fine one around the camera (about 12 cm per texel) and a coarse one
/// for the distance (about 2 m per texel, where a texel covers less than a pixel anyway).
inline constexpr std::array<float, 2> kRoadWetnessMapHalfExtents {64.0F, 1024.0F};

/**
 * @struct RoadWetnessMapLevel
 * @brief Placement of one level of the wetness map: a square of the ground, seen from above.
 */
struct RoadWetnessMapLevel {
    glm::vec2 center {0.0F};   ///< Center of the square in the OSI world frame, snapped to whole texels.
    float half_extent = 0.0F;  ///< Half side length of the square in meters.

    /// @return Orthographic projection from the world (x, y) onto the square, as clip space of the level's layer.
    [[nodiscard]] glm::mat4 Projection() const;
    /// @return (center x, center y, 1 / side length, 0): what the forward shader maps a world position with.
    [[nodiscard]] glm::vec4 ShaderParameters() const;
};

/**
 * @brief Places a level of the wetness map around a point.
 *
 * The center is snapped to whole texels, so that the texels stay fixed on the ground while the camera moves; otherwise
 * the edges of the wet lanes would shimmer.
 *
 * @param focus The point the level is centered on, e.g. the camera position.
 * @param half_extent Half side length of the level in meters.
 * @param resolution Texels per side.
 * @return The placement.
 */
RoadWetnessMapLevel PlaceRoadWetnessMapLevel(const glm::vec2& focus, float half_extent, int resolution = kRoadWetnessMapResolution);

/**
 * @brief The wetness of the road surfaces as a top-down map around the camera, for the forward shader.
 *
 * A two-layer RGBA8 texture array: the lane surfaces (see visualization::LaneWetnessTriangles()) are drawn into a fine
 * level near the camera and a coarse level for the distance, with maximum blending, so where lanes overlap the wetter
 * one wins. Red is the water film, green one minus the puddle threshold, blue the standing water (see
 * visualization::WetnessMapColor()); black, the cleared map, is a dry surface.
 *
 * Requires a current OpenGL 4.5 Core context for every call, including destruction.
 */
class RoadWetnessMap {
   public:
    /**
     * @brief Compiles the shader and creates the texture and the framebuffers.
     * @param error Receives the compiler or linker message on failure; may be nullptr.
     * @return The map, or nullptr on failure.
     */
    static std::unique_ptr<RoadWetnessMap> Create(std::string* error);

    /**
     * @brief Draws the lane surfaces into both levels around a point.
     *
     * The mesh is uploaded only when another one is passed. OpenGL state afterwards: blending disabled with the blend
     * equation GL_FUNC_ADD, depth test, face culling and scissor test disabled, no framebuffer, program or vertex array
     * bound. The caller restores its framebuffer and viewport.
     *
     * @param triangles The wet lane surfaces; must not be null or empty.
     * @param focus The point the levels are centered on.
     */
    void Update(const std::shared_ptr<const std::vector<FlatVertex>>& triangles, const glm::vec2& focus);

    /// @return The texture array to sample.
    [[nodiscard]] GLuint Texture() const { return texture_.Get(); }

    /// @return The placement of both levels of the last Update().
    [[nodiscard]] const std::array<RoadWetnessMapLevel, 2>& Levels() const { return levels_; }

   private:
    RoadWetnessMap(ShaderProgram program, UniqueTexture texture, std::array<UniqueFrameBuffer, 2> framebuffers, UniqueBuffer buffer, UniqueVertexArray vertex_array);

    ShaderProgram program_;
    UniqueTexture texture_;
    std::array<UniqueFrameBuffer, 2> framebuffers_;
    UniqueBuffer buffer_;
    UniqueVertexArray vertex_array_;
    std::shared_ptr<const std::vector<FlatVertex>> uploaded_;  ///< The mesh in buffer_.
    GLsizei vertex_count_ = 0;
    std::array<RoadWetnessMapLevel, 2> levels_ {};
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_WEATHER_ROAD_WETNESS_MAP_H_
