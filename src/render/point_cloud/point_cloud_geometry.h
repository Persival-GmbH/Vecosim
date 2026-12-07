// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_GEOMETRY_H_
#define VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_GEOMETRY_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::render {

/// How the points of a cloud are colored; the values match the `coloring` uniform of point_cloud.fs.glsl.
enum class PointColoring : std::uint8_t {
    kColormap = 0,        ///< The value of each point, mapped to the colormap.
    kDistinctColors = 1,  ///< The value of each point is an index into the distinct colors (coloring by object ID).
    kSolid = 2,           ///< One color for all points.
};

/// Shape of a point on screen; the values match the `shape` uniform of point_cloud.fs.glsl.
enum class PointSprite : std::uint8_t {
    kCircle = 0,  ///< Filled circle.
    kRing = 1,    ///< Ring.
    kRose = 2,    ///< Five-petal rose.
    kSquare = 3,  ///< Filled square.
    kStar = 4,    ///< Rounded five-pointed star.
};

/**
 * @brief One point cloud to draw, e.g. the detections of one sensor.
 *
 * The points and values are uploaded only when other vectors are passed for the same position in the list of clouds,
 * so pass the same pointers as long as they do not change: positions once per message, values once per message and
 * color channel.
 */
struct PointCloudDrawItem {
    /// Points in the cloud's own frame (e.g. the sensor frame). Null or empty draws nothing.
    std::shared_ptr<const std::vector<glm::vec3>> positions;

    /// One value per point for kColormap and kDistinctColors; ignored for kSolid. Must match positions in size,
    /// otherwise the cloud is drawn solid.
    std::shared_ptr<const std::vector<float>> values;

    glm::mat4 model_matrix {1.0F};                   ///< From the cloud's frame to the world.
    PointColoring coloring = PointColoring::kSolid;  ///< How the points are colored.
    glm::vec3 solid_color {1.0F};                    ///< Display color for kSolid, shown unchanged on screen.
    float colormap_scale = 0.0F;                     ///< Colormap position of a value: value * colormap_scale + colormap_offset.
    float colormap_offset = 0.5F;                    ///< See colormap_scale.
    float size_pixels = 5.0F;                        ///< Point size in logical pixels.
    PointSprite shape = PointSprite::kCircle;        ///< Point shape.
};

/**
 * @brief Capacity of a point buffer for a number of points.
 *
 * A buffer that is large enough is kept; otherwise it grows to 1.5 times the points, so that a slowly growing number of
 * points does not reallocate on every message.
 *
 * @param allocated Points the buffer holds now.
 * @param required Points that have to fit.
 * @return The capacity to use; equal to allocated if no reallocation is needed.
 */
std::size_t PointBufferCapacity(std::size_t allocated, std::size_t required);

/**
 * @brief Point size in device pixels (gl_PointSize).
 *
 * The size is set in logical pixels like the rest of the user interface, so it is scaled by the device pixel ratio
 * (e.g. 2 on a high-DPI display) and limited to what the GPU can draw.
 *
 * @param size_pixels Size in logical pixels.
 * @param device_pixel_ratio Device pixels per logical pixel; a value that is not positive counts as 1.
 * @param minimum_size Smallest point size of the GPU (GL_POINT_SIZE_RANGE).
 * @param maximum_size Largest point size of the GPU (GL_POINT_SIZE_RANGE).
 * @return The size.
 */
float DevicePointSize(float size_pixels, float device_pixel_ratio, float minimum_size, float maximum_size);

/**
 * @brief Decodes a colormap of 0xRRGGBB entries into RGBA8 texels for a texture.
 * @param colormap The colormap, e.g. scene::SceneStyle::kPointColormap.
 * @return Four bytes per entry, alpha 255.
 */
template <std::size_t count>
std::array<std::uint8_t, count * 4> ColormapTexels(const std::array<std::uint32_t, count>& colormap) {
    constexpr std::uint32_t kByteMask = 0xFFU;
    constexpr int kRedShift = 16;
    constexpr int kGreenShift = 8;
    std::array<std::uint8_t, count * 4> texels {};
    for (std::size_t i = 0; i < count; ++i) {
        texels.at(i * 4) = static_cast<std::uint8_t>((colormap.at(i) >> kRedShift) & kByteMask);
        texels.at((i * 4) + 1) = static_cast<std::uint8_t>((colormap.at(i) >> kGreenShift) & kByteMask);
        texels.at((i * 4) + 2) = static_cast<std::uint8_t>(colormap.at(i) & kByteMask);
        texels.at((i * 4) + 3) = static_cast<std::uint8_t>(kByteMask);
    }
    return texels;
}

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_POINT_CLOUD_POINT_CLOUD_GEOMETRY_H_
