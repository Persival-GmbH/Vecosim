// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "texture/block_compression.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::texture {
namespace {

using Pixel = std::array<std::uint8_t, 4>;

// Expands a 5:6:5 color to 8 bits per channel, as GPUs do.
Pixel From565(const unsigned color) {
    const unsigned red = (color >> 11U) & 31U;
    const unsigned green = (color >> 5U) & 63U;
    const unsigned blue = color & 31U;
    return {static_cast<std::uint8_t>((red << 3U) | (red >> 2U)), static_cast<std::uint8_t>((green << 2U) | (green >> 4U)), static_cast<std::uint8_t>((blue << 3U) | (blue >> 2U)),
            255};
}

// Decodes pixel (x, y) of a BC1 color block in four-color mode (the only mode the encoder writes for opaque blocks).
Pixel DecodeBc1(const std::uint8_t* block, const int x, const int y) {
    const unsigned color0 = block[0] | (block[1] << 8U);
    const unsigned color1 = block[2] | (block[3] << 8U);
    const unsigned index = (block[4 + y] >> (2U * static_cast<unsigned>(x))) & 3U;
    const Pixel c0 = From565(color0);
    const Pixel c1 = From565(color1);
    Pixel result {};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const unsigned a = c0[channel];
        const unsigned b = c1[channel];
        const unsigned values[4] = {a, b, (2 * a + b) / 3, (a + 2 * b) / 3};
        result[channel] = static_cast<std::uint8_t>(values[index]);
    }
    result[3] = 255;
    return result;
}

// Decodes the alpha of pixel (x, y) of a BC3 alpha block (only the end points, enough for two-valued blocks).
std::uint8_t DecodeBc3Alpha(const std::uint8_t* block, const int x, const int y) {
    std::uint64_t bits = 0;
    for (int i = 7; i >= 2; --i) {
        bits = (bits << 8U) | block[i];
    }
    const auto index = static_cast<unsigned>((bits >> (3U * static_cast<unsigned>(y * 4 + x))) & 7U);
    if (index > 1 && block[0] > block[1]) {
        return static_cast<std::uint8_t>(((8 - index) * block[0] + (index - 1) * block[1]) / 7);
    }
    if (index == 6 && block[0] <= block[1]) {
        return 0;
    }
    if (index == 7 && block[0] <= block[1]) {
        return 255;
    }
    return index == 0 ? block[0] : block[1];
}

RgbaImage Solid(const int width, const int height, const Pixel& pixel) {
    RgbaImage image {width, height, {}};
    for (int i = 0; i < width * height; ++i) {
        image.pixels.insert(image.pixels.end(), pixel.begin(), pixel.end());
    }
    return image;
}

TEST(BlockCompressionTest, LevelSizeCountsWholeBlocks) {
    EXPECT_EQ(BlockBytes(BlockFormat::kBc1), 8U);
    EXPECT_EQ(BlockBytes(BlockFormat::kBc3), 16U);
    EXPECT_EQ(CompressedLevelSize(BlockFormat::kBc1, 4, 4), 8U);
    EXPECT_EQ(CompressedLevelSize(BlockFormat::kBc1, 5, 4), 16U);
    EXPECT_EQ(CompressedLevelSize(BlockFormat::kBc3, 1, 1), 16U);
    EXPECT_EQ(CompressedLevelSize(BlockFormat::kBc3, 4096, 4096), 4096U * 4096U);
}

TEST(BlockCompressionTest, Bc1KeepsTwoColorsThatFitInto565) {
    const Pixel red = From565(0xF800U);
    const Pixel blue = From565(0x001FU);
    RgbaImage image {4, 4, {}};
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const Pixel& pixel = x < 2 ? red : blue;
            image.pixels.insert(image.pixels.end(), pixel.begin(), pixel.end());
        }
    }

    const CompressedLevel level = CompressLevel(image, BlockFormat::kBc1);

    ASSERT_EQ(level.data.size(), 8U);
    EXPECT_EQ(level.width, 4);
    EXPECT_EQ(level.height, 4);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            EXPECT_EQ(DecodeBc1(level.data.data(), x, y), x < 2 ? red : blue) << x << ", " << y;
        }
    }
}

TEST(BlockCompressionTest, Bc3KeepsAlpha) {
    RgbaImage image = Solid(4, 4, {128, 128, 128, 255});
    for (int i = 0; i < 8; ++i) {
        image.pixels[static_cast<std::size_t>(i) * kRgbaBytes + 3] = 0;  // upper half transparent
    }

    const CompressedLevel level = CompressLevel(image, BlockFormat::kBc3);

    ASSERT_EQ(level.data.size(), 16U);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            EXPECT_EQ(DecodeBc3Alpha(level.data.data(), x, y), y < 2 ? 0 : 255) << x << ", " << y;
        }
    }
}

TEST(BlockCompressionTest, PartialBlocksRepeatTheLastRowAndColumn) {
    const Pixel green = From565(0x07E0U);

    const CompressedLevel level = CompressLevel(Solid(5, 2, green), BlockFormat::kBc1);

    ASSERT_EQ(level.data.size(), 16U);  // two blocks
    for (std::size_t block = 0; block < 2; ++block) {
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                EXPECT_EQ(DecodeBc1(&level.data[block * 8], x, y), green);
            }
        }
    }
}

TEST(BlockCompressionTest, OpaqueImagesBecomeBc1WithACompleteMipmapChain) {
    const CompressedTexture texture = CompressWithMipmaps(Solid(16, 4, {10, 20, 30, 255}));

    EXPECT_EQ(texture.format, BlockFormat::kBc1);
    ASSERT_EQ(texture.levels.size(), 5U);  // 16x4, 8x2, 4x1, 2x1, 1x1
    EXPECT_EQ(texture.levels[1].width, 8);
    EXPECT_EQ(texture.levels[1].height, 2);
    EXPECT_EQ(texture.levels[4].width, 1);
    EXPECT_EQ(texture.levels[4].height, 1);
    EXPECT_TRUE(IsValid(texture));
}

TEST(BlockCompressionTest, ImagesWithAlphaBecomeBc3) {
    const CompressedTexture texture = CompressWithMipmaps(Solid(2, 2, {10, 20, 30, 128}));

    EXPECT_EQ(texture.format, BlockFormat::kBc3);
    EXPECT_EQ(texture.levels.size(), 2U);
    EXPECT_TRUE(IsValid(texture));
}

TEST(BlockCompressionTest, IsValidRejectsInconsistentTextures) {
    const CompressedTexture valid = CompressWithMipmaps(Solid(8, 8, {1, 2, 3, 255}));
    ASSERT_TRUE(IsValid(valid));

    EXPECT_FALSE(IsValid(CompressedTexture {}));

    CompressedTexture truncated = valid;
    truncated.levels[1].data.pop_back();
    EXPECT_FALSE(IsValid(truncated));

    CompressedTexture wrong_size = valid;
    wrong_size.levels[2].width = 3;
    EXPECT_FALSE(IsValid(wrong_size));

    CompressedTexture wrong_format = valid;
    wrong_format.format = BlockFormat::kBc3;  // the data has BC1 sizes
    EXPECT_FALSE(IsValid(wrong_format));

    CompressedTexture too_many = valid;
    too_many.levels.push_back(too_many.levels.back());
    EXPECT_FALSE(IsValid(too_many));

    CompressedTexture only_full_size = valid;
    only_full_size.levels.resize(1);
    EXPECT_TRUE(IsValid(only_full_size));
}

}  // namespace
}  // namespace vecosim::texture
