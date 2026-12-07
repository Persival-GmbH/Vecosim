// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_OVERLAY_OVERLAY_GEOMETRY_H_
#define VECOSIM_RENDER_OVERLAY_OVERLAY_GEOMETRY_H_

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::render {

/**
 * @brief Line segments of one color and width, drawn as thick lines (lanes, bounding boxes, information lines).
 *
 * OpenGL Core profiles do not guarantee line widths above one pixel, so lines are expanded into thin cuboids by a
 * geometry shader. The width is either fixed in the world or kept constant on screen.
 */
struct LineSet {
    std::vector<glm::vec3> segments;  ///< Pairs of end points in the OSI world frame; an odd last point is ignored.
    glm::vec4 color {1.0F};           ///< RGBA color, written to the scene unlit.

    /// Half the width in meters (the geometry shader expands each segment by this much to every side). Used when
    /// screen_width_pixels is not positive, or as a fallback when the screen width cannot be converted.
    float half_width = 0.01F;

    /// Width on screen in pixels; positive to keep the lines this wide at any zoom level, see ResolveHalfWidth().
    float screen_width_pixels = 0.0F;

    /// Point at whose depth the screen width is exact, e.g. the center of a bounding box. Only for a screen width.
    glm::vec3 screen_width_anchor {0.0F};
};

/**
 * @brief One end point of a segment as the thick-line shaders read it.
 */
struct LineVertex {
    glm::vec3 position {0.0F};  ///< World position (location 0).
    float half_width = 0.0F;    ///< Half width in meters (location 1).
    glm::vec4 color {1.0F};     ///< RGBA color (location 2).
};

/**
 * @brief One vertex of an unlit, flat-colored triangle mesh, e.g. the lane boundaries.
 */
struct FlatVertex {
    glm::vec3 position {0.0F};  ///< World position (location 0).
    glm::vec3 color {1.0F};     ///< RGB color (location 1).
};

/**
 * @brief Converts a line width on screen into the half width in the world the line geometry shader expects.
 *
 * For a perspective projection, a world-space offset h at view depth d covers `projection_scale_y * h *
 * viewport_height / (2 * d)` pixels, where projection_scale_y is the [1][1] element of the projection matrix
 * (1 / tan(fovy / 2)). The geometry shader expands each line by +/- the half width, so the line covers
 * `projection_scale_y * half_width * viewport_height / d` pixels; this function inverts that relation.
 *
 * @param line_width_pixels The desired line width in pixels.
 * @param view_distance The distance from the camera along the viewing direction, in meters; its sign is ignored.
 * @param projection_scale_y The [1][1] element of the perspective projection matrix.
 * @param viewport_height The viewport height in pixels.
 * @return The half width in meters, or 0 if the inputs cannot describe a projection.
 */
float ComputeWorldThicknessForScreenWidth(float line_width_pixels, float view_distance, float projection_scale_y, int viewport_height);

/**
 * @brief The half width a line set is drawn with in the current view.
 *
 * Either LineSet::half_width or, for a screen width, the half width that covers that many pixels at the view
 * distance of the anchor. Because one width is used for the whole set, the screen width is exact at the anchor's
 * depth and varies marginally across the set's own depth range.
 *
 * @param lines The line set.
 * @param view_matrix World to camera.
 * @param projection_matrix Camera to clip space.
 * @param viewport_height Viewport height in pixels.
 * @return The half width in meters.
 */
float ResolveHalfWidth(const LineSet& lines, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, int viewport_height);

/// Which line sets BuildLineVertices() includes.
enum class LineWidthKind : std::uint8_t {
    kAll,         ///< All line sets.
    kWorldWidth,  ///< Only sets with a width in meters (screen_width_pixels not positive); independent of the camera.
    kScreenWidth  ///< Only sets with a width in pixels; their vertices change with the camera.
};

/**
 * @brief Builds the vertices of the line sets for one draw call (GL_LINES, two vertices per segment).
 *
 * Segments with a non-finite end point are left out, and a non-finite width falls back to LineSet::half_width.
 *
 * @param line_sets The lines.
 * @param view_matrix World to camera.
 * @param projection_matrix Camera to clip space.
 * @param viewport_height Viewport height in pixels.
 * @param kind The sets to include.
 * @return The vertices.
 */
std::vector<LineVertex> BuildLineVertices(const std::vector<LineSet>& line_sets, const glm::mat4& view_matrix, const glm::mat4& projection_matrix, int viewport_height,
                                          LineWidthKind kind = LineWidthKind::kAll);

/**
 * @brief The 12 edges of a box, as segment end points.
 * @param box_matrix Transform of the unit box (-0.5 to 0.5 on every axis) into the world, e.g. pose times dimension.
 * @return 24 points, two per edge: the four bottom edges, the four top edges, then the four vertical edges.
 */
std::vector<glm::vec3> BoxEdgeSegments(const glm::mat4& box_matrix);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_OVERLAY_OVERLAY_GEOMETRY_H_
