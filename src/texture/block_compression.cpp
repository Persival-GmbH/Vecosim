// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "texture/block_compression.h"

#include <algorithm>
#include <array>
#include <utility>

#define STB_DXT_STATIC          // NOLINT(cppcoreguidelines-macro-usage): stb_dxt configuration
#define STB_DXT_IMPLEMENTATION  // NOLINT(cppcoreguidelines-macro-usage): stb_dxt configuration
#include <stb_dxt.h>

namespace vecosim::texture {

namespace {

constexpr int kBlockExtent = 4;
constexpr std::size_t kBc1BlockBytes = 8;
constexpr std::size_t kBc3BlockBytes = 16;

std::size_t BlockCount(const int extent) { return static_cast<std::size_t>((extent + kBlockExtent - 1) / kBlockExtent); }

}  // namespace

std::size_t BlockBytes(const BlockFormat format) { return format == BlockFormat::kBc1 ? kBc1BlockBytes : kBc3BlockBytes; }

std::size_t CompressedLevelSize(const BlockFormat format, const int width, const int height) { return BlockCount(width) * BlockCount(height) * BlockBytes(format); }

bool IsValid(const CompressedTexture& texture) {
    if (texture.levels.empty() || texture.levels.front().width <= 0 || texture.levels.front().height <= 0 ||
        texture.levels.size() > static_cast<std::size_t>(MipLevelCount(texture.levels.front().width, texture.levels.front().height))) {
        return false;
    }
    int width = texture.levels.front().width;
    int height = texture.levels.front().height;
    for (const CompressedLevel& level : texture.levels) {
        if (level.width != width || level.height != height || level.data.size() != CompressedLevelSize(texture.format, width, height)) {
            return false;
        }
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
    }
    return true;
}

CompressedLevel CompressLevel(const RgbaImage& image, const BlockFormat format) {
    CompressedLevel level {image.width, image.height, std::vector<std::uint8_t>(CompressedLevelSize(format, image.width, image.height))};
    const std::size_t block_bytes = BlockBytes(format);
    const int alpha = format == BlockFormat::kBc3 ? 1 : 0;
    std::array<std::uint8_t, static_cast<std::size_t>(kBlockExtent * kBlockExtent) * kRgbaBytes> block {};
    std::uint8_t* target = level.data.data();
    for (int block_y = 0; block_y < image.height; block_y += kBlockExtent) {
        for (int block_x = 0; block_x < image.width; block_x += kBlockExtent) {
            std::size_t offset = 0;
            for (int y = 0; y < kBlockExtent; ++y) {
                const auto row = static_cast<std::size_t>(std::min(block_y + y, image.height - 1)) * static_cast<std::size_t>(image.width);
                for (int x = 0; x < kBlockExtent; ++x) {
                    const auto source = (row + static_cast<std::size_t>(std::min(block_x + x, image.width - 1))) * kRgbaBytes;
                    std::copy_n(image.pixels.begin() + static_cast<std::ptrdiff_t>(source), kRgbaBytes, block.begin() + static_cast<std::ptrdiff_t>(offset));
                    offset += kRgbaBytes;
                }
            }
            stb_compress_dxt_block(target, block.data(), alpha, STB_DXT_NORMAL);
            target += block_bytes;  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): within level.data
        }
    }
    return level;
}

CompressedTexture CompressWithMipmaps(RgbaImage image) {
    CompressedTexture texture;
    texture.format = IsOpaque(image) ? BlockFormat::kBc1 : BlockFormat::kBc3;
    const int level_count = MipLevelCount(image.width, image.height);
    texture.levels.reserve(static_cast<std::size_t>(level_count));
    for (int level = 0; level < level_count; ++level) {
        if (level > 0) {
            image = Downsample(image);
        }
        texture.levels.push_back(CompressLevel(image, texture.format));
    }
    return texture;
}

}  // namespace vecosim::texture
