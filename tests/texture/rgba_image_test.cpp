// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "texture/rgba_image.h"

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::texture {
namespace {

using Bytes = std::vector<std::uint8_t>;

TEST(ExpandToRgbaTest, KeepsRgbaPixels) {
    const Bytes pixels {1, 2, 3, 4, 5, 6, 7, 8};

    const auto image = ExpandToRgba(pixels, 2, 1, 4);

    ASSERT_TRUE(image);
    EXPECT_EQ(image->width, 2);
    EXPECT_EQ(image->height, 1);
    EXPECT_EQ(image->pixels, pixels);
}

TEST(ExpandToRgbaTest, GrayBecomesOpaqueGrayRgb) {
    const auto image = ExpandToRgba(Bytes {10, 20}, 1, 2, 1);

    ASSERT_TRUE(image);
    EXPECT_EQ(image->pixels, (Bytes {10, 10, 10, 255, 20, 20, 20, 255}));
}

TEST(ExpandToRgbaTest, GrayAndAlphaBecomesGrayRgbWithAlpha) {
    const auto image = ExpandToRgba(Bytes {10, 99}, 1, 1, 2);

    ASSERT_TRUE(image);
    EXPECT_EQ(image->pixels, (Bytes {10, 10, 10, 99}));
}

TEST(ExpandToRgbaTest, RgbBecomesOpaque) {
    const auto image = ExpandToRgba(Bytes {1, 2, 3}, 1, 1, 3);

    ASSERT_TRUE(image);
    EXPECT_EQ(image->pixels, (Bytes {1, 2, 3, 255}));
}

TEST(ExpandToRgbaTest, RejectsInvalidInput) {
    EXPECT_FALSE(ExpandToRgba(Bytes {1, 2, 3}, 1, 1, 4));  // too few pixels
    EXPECT_FALSE(ExpandToRgba(Bytes {1}, 1, 1, 5));        // unsupported component count
    EXPECT_FALSE(ExpandToRgba(Bytes {1}, 1, 1, 0));
    EXPECT_FALSE(ExpandToRgba(Bytes {}, 0, 1, 4));  // empty
    EXPECT_FALSE(ExpandToRgba(Bytes {1}, 1, -1, 1));
}

TEST(DownsampleTest, AveragesTwoByTwoPixels) {
    const RgbaImage image {2, 2, {0, 0, 0, 255, 100, 0, 0, 255, 0, 200, 0, 255, 0, 0, 51, 255}};

    const RgbaImage half = Downsample(image);

    EXPECT_EQ(half.width, 1);
    EXPECT_EQ(half.height, 1);
    EXPECT_EQ(half.pixels, (Bytes {25, 50, 13, 255}));  // rounded: 100/4, 200/4, 51/4 = 12.75
}

TEST(DownsampleTest, HalvesTheSizeLikeOpenGlMipmapLevels) {
    const RgbaImage image {5, 3, Bytes(std::size_t {5} * 3 * kRgbaBytes, 7)};

    const RgbaImage half = Downsample(image);

    EXPECT_EQ(half.width, 2);
    EXPECT_EQ(half.height, 1);
    EXPECT_EQ(half.pixels, Bytes(2 * kRgbaBytes, 7));
}

TEST(DownsampleTest, OnePixelWideImagesStayOnePixelWide) {
    const RgbaImage image {1, 2, {0, 0, 0, 0, 255, 255, 255, 255}};

    const RgbaImage half = Downsample(image);

    EXPECT_EQ(half.width, 1);
    EXPECT_EQ(half.height, 1);
    EXPECT_EQ(half.pixels, (Bytes {128, 128, 128, 128}));
}

TEST(IsOpaqueTest, ChecksEveryAlpha) {
    EXPECT_TRUE(IsOpaque(RgbaImage {2, 1, {1, 2, 3, 255, 4, 5, 6, 255}}));
    EXPECT_FALSE(IsOpaque(RgbaImage {2, 1, {1, 2, 3, 255, 4, 5, 6, 254}}));
}

TEST(MipLevelCountTest, CountsLevelsDownToOnePixel) {
    EXPECT_EQ(MipLevelCount(1, 1), 1);
    EXPECT_EQ(MipLevelCount(2, 1), 2);
    EXPECT_EQ(MipLevelCount(4096, 4096), 13);
    EXPECT_EQ(MipLevelCount(5, 3), 3);  // 5x3, 2x1, 1x1
    EXPECT_EQ(MipLevelCount(1, 1000), 10);
}

}  // namespace
}  // namespace vecosim::texture
