// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/gpu_model_eviction.h"

#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

constexpr std::uint64_t kIdleFrames = 600;

TEST(GpuModelEvictionTest, KeepsAModelSomeoneElseHoldsWhileItIsDrawn) {
    EXPECT_FALSE(ShouldEvictGpuModel(0, kIdleFrames, 3, true)) << "the loader or the scene holds it too";
    EXPECT_FALSE(ShouldEvictGpuModel(kIdleFrames, kIdleFrames, 2, false));
}

TEST(GpuModelEvictionTest, DeletesAModelNotDrawnForTooLong) { EXPECT_TRUE(ShouldEvictGpuModel(kIdleFrames + 1, kIdleFrames, 5, true)); }

TEST(GpuModelEvictionTest, DeletesAModelOnlyTheGpuCacheHolds) {
    EXPECT_TRUE(ShouldEvictGpuModel(0, kIdleFrames, 2, true)) << "the entry and the GPU copy";
    EXPECT_TRUE(ShouldEvictGpuModel(0, kIdleFrames, 1, false)) << "the entry of a model without anything to draw";
}

}  // namespace
}  // namespace vecosim::visualization
