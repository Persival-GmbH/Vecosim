// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TEXTURE_RGBA_IMAGE_H_
#define VECOSIM_TEXTURE_RGBA_IMAGE_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vecosim::texture {

/**
 * @brief An image with 8-bit RGBA pixels, rows from top to bottom without padding.
 */
struct RgbaImage {
    int width = 0;                     ///< Width in pixels.
    int height = 0;                    ///< Height in pixels.
    std::vector<std::uint8_t> pixels;  ///< width * height * 4 bytes.
};

/// Number of bytes of an RGBA pixel.
inline constexpr std::size_t kRgbaBytes = 4;

/**
 * @brief Expands a decoded 8-bit image with 1 to 4 components to RGBA.
 *
 * The components are read the way the shaders expect them (the same mapping as the texture swizzle of uncompressed
 * uploads): gray as gray RGB with opaque alpha, gray and alpha as gray RGB with that alpha, RGB with opaque alpha.
 *
 * @param pixels The pixels, width * height * components bytes, rows without padding.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param components Components per pixel, 1 to 4.
 * @return The RGBA image, or no value if the size or the component count is invalid or there are too few pixels.
 */
std::optional<RgbaImage> ExpandToRgba(const std::vector<std::uint8_t>& pixels, int width, int height, int components);

/**
 * @brief Halves an image with a 2x2 box filter, as for the next mipmap level.
 *
 * The result is max(1, width / 2) by max(1, height / 2) pixels, like the mipmap levels of OpenGL. Each pixel averages
 * the 2x2 source pixels at twice its position (rounded); sources beyond the last row or column repeat it, so an odd
 * last row or column is dropped like in OpenGL's level sizes.
 *
 * @param image The image; must not be empty.
 * @return The next smaller image.
 */
RgbaImage Downsample(const RgbaImage& image);

/**
 * @param image The image.
 * @return True if every pixel has alpha 255.
 */
bool IsOpaque(const RgbaImage& image);

/**
 * @param width Width of the largest level in pixels, at least 1.
 * @param height Height of the largest level in pixels, at least 1.
 * @return Number of levels of a complete mipmap chain down to 1x1, floor(log2(max(width, height))) + 1.
 */
int MipLevelCount(int width, int height);

}  // namespace vecosim::texture

#endif  // VECOSIM_TEXTURE_RGBA_IMAGE_H_
