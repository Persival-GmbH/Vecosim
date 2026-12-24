// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TEXTURE_BLOCK_COMPRESSION_H_
#define VECOSIM_TEXTURE_BLOCK_COMPRESSION_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "texture/rgba_image.h"

namespace vecosim::texture {

/**
 * @brief GPU block compression formats; both store 4x4 pixel blocks.
 */
enum class BlockFormat : std::uint8_t {
    kBc1,  ///< BC1 (DXT1): RGB, 8 bytes per block; for opaque images.
    kBc3   ///< BC3 (DXT5): RGBA, 16 bytes per block (a BC1 color block and an interpolated alpha block).
};

/**
 * @brief One mipmap level of a block-compressed texture.
 */
struct CompressedLevel {
    int width = 0;                   ///< Width in pixels (not rounded up to whole blocks).
    int height = 0;                  ///< Height in pixels (not rounded up to whole blocks).
    std::vector<std::uint8_t> data;  ///< The blocks, row by row; CompressedLevelSize() bytes.
};

/**
 * @brief A block-compressed texture with its mipmap levels, ready for upload.
 */
struct CompressedTexture {
    BlockFormat format = BlockFormat::kBc3;  ///< Format of all levels.
    std::vector<CompressedLevel> levels;     ///< Level 0 (full size) first, then each level half the size down to 1x1.
};

/**
 * @brief The compressed textures of a glTF model by image index; no value where an image was not compressed.
 */
using CompressedImages = std::vector<std::optional<CompressedTexture>>;

/**
 * @param format The block format.
 * @return Bytes per 4x4 block.
 */
std::size_t BlockBytes(BlockFormat format);

/**
 * @param format The block format.
 * @param width Width in pixels, at least 1.
 * @param height Height in pixels, at least 1.
 * @return Bytes of a compressed image of that size: whole blocks, a partial block at the edges counts fully.
 */
std::size_t CompressedLevelSize(BlockFormat format, int width, int height);

/**
 * @brief Checks that a texture can be uploaded as it is: at least one level, a positive full size, each further level
 * half the size of the previous one (at least 1), at most a complete chain, and every level with exactly
 * CompressedLevelSize() bytes.
 * @param texture The texture.
 * @return True if the texture is valid.
 */
bool IsValid(const CompressedTexture& texture);

/**
 * @brief Compresses an image into blocks.
 *
 * Blocks at the right and bottom edges of images whose size is not a multiple of 4 repeat the last column or row.
 *
 * @param image The image; must not be empty.
 * @param format The block format; BC1 ignores alpha.
 * @return The compressed level.
 */
CompressedLevel CompressLevel(const RgbaImage& image, BlockFormat format);

/**
 * @brief Compresses an image with a complete chain of box-filtered mipmap levels.
 *
 * Opaque images become BC1, the others BC3. Both match the video memory of the driver's own compression (DXT5) or
 * use half of it, and compressing on a worker thread avoids the driver's compression on the rendering thread.
 *
 * @param image The full-size image; must not be empty.
 * @return The texture with MipLevelCount() levels.
 */
CompressedTexture CompressWithMipmaps(RgbaImage image);

}  // namespace vecosim::texture

#endif  // VECOSIM_TEXTURE_BLOCK_COMPRESSION_H_
