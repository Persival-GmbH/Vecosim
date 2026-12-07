// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/gpu_memory_info.h"

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

TEST(GpuMemoryInfoTest, SelectsTheNvidiaQuery) { EXPECT_EQ(SelectGpuMemoryQuery({"GL_ARB_debug_output", "GL_NVX_gpu_memory_info"}), GpuMemoryQuery::kNvx); }

TEST(GpuMemoryInfoTest, SelectsTheAmdQuery) { EXPECT_EQ(SelectGpuMemoryQuery({"GL_ATI_meminfo", "GL_KHR_debug"}), GpuMemoryQuery::kAti); }

TEST(GpuMemoryInfoTest, PrefersTheNvidiaQueryIfBothAreSupported) { EXPECT_EQ(SelectGpuMemoryQuery({"GL_ATI_meminfo", "GL_NVX_gpu_memory_info"}), GpuMemoryQuery::kNvx); }

TEST(GpuMemoryInfoTest, HasNoQueryWithoutTheExtensions) {
    EXPECT_EQ(SelectGpuMemoryQuery({}), GpuMemoryQuery::kNone);
    // Only exact names count, not prefixes.
    EXPECT_EQ(SelectGpuMemoryQuery({"GL_NVX_gpu_memory_info_extended", "GL_ATI"}), GpuMemoryQuery::kNone);
}

TEST(GpuMemoryInfoTest, ConvertsKibibytesToBytes) {
    EXPECT_EQ(GpuMemoryBytesFromKibibytes(1), 1024);
    EXPECT_EQ(GpuMemoryBytesFromKibibytes(8LL * 1024 * 1024), 8LL * 1024 * 1024 * 1024);
}

TEST(GpuMemoryInfoTest, ZeroOrNegativeMemoryIsUnknown) {
    EXPECT_FALSE(GpuMemoryBytesFromKibibytes(0).has_value());
    EXPECT_FALSE(GpuMemoryBytesFromKibibytes(-5).has_value());
}

}  // namespace
}  // namespace vecosim::render
