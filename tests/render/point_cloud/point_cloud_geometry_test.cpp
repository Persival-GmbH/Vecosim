// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/point_cloud/point_cloud_geometry.h"

#include <cmath>

#include <gtest/gtest.h>

#include "scene/scene_style.h"

namespace vecosim::render {
namespace {

TEST(PointBufferCapacityTest, AnEmptyBufferIsAllocatedForAnyPoint) { EXPECT_EQ(PointBufferCapacity(0, 1), 1U); }

TEST(PointBufferCapacityTest, ABufferThatIsBigEnoughIsReused) {
    EXPECT_EQ(PointBufferCapacity(100, 100), 100U);
    EXPECT_EQ(PointBufferCapacity(100, 10), 100U);
}

TEST(PointBufferCapacityTest, ABufferThatIsTooSmallGrowsWithHeadroom) { EXPECT_EQ(PointBufferCapacity(100, 130000), 195000U); }

TEST(PointBufferCapacityTest, AnEmptyCloudNeedsNoAllocation) { EXPECT_EQ(PointBufferCapacity(0, 0), 0U); }

TEST(DevicePointSizeTest, ScalesByTheDevicePixelRatio) { EXPECT_FLOAT_EQ(DevicePointSize(5.0F, 2.0F, 1.0F, 64.0F), 10.0F); }

TEST(DevicePointSizeTest, StaysWithinTheLimitsOfTheGpu) {
    EXPECT_FLOAT_EQ(DevicePointSize(100.0F, 2.0F, 1.0F, 64.0F), 64.0F);
    EXPECT_FLOAT_EQ(DevicePointSize(0.1F, 1.0F, 1.0F, 64.0F), 1.0F);
}

TEST(DevicePointSizeTest, AnInvalidRatioCountsAsOne) {
    EXPECT_FLOAT_EQ(DevicePointSize(5.0F, 0.0F, 1.0F, 64.0F), 5.0F);
    EXPECT_FLOAT_EQ(DevicePointSize(5.0F, std::nanf(""), 1.0F, 64.0F), 5.0F);
}

TEST(ColormapTexelsTest, DecodesTheColormapIntoOpaqueRgbaBytes) {
    const auto texels = ColormapTexels(scene::SceneStyle::kPointColormap);

    // Violet at the start, red at the end.
    EXPECT_EQ(texels.at(0), 0x7E);
    EXPECT_EQ(texels.at(1), 0x06);
    EXPECT_EQ(texels.at(2), 0xFF);
    EXPECT_EQ(texels.at(3), 0xFF);
    const std::size_t last = (scene::SceneStyle::kPointColormapSize - 1) * 4;
    EXPECT_EQ(texels.at(last), 0xFF);
    EXPECT_EQ(texels.at(last + 1), 0x03);
    EXPECT_EQ(texels.at(last + 2), 0x07);
}

}  // namespace
}  // namespace vecosim::render
