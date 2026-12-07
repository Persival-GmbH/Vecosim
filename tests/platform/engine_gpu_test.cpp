// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/engine_gpu.h"

#include <gtest/gtest.h>

namespace vecosim::platform {
namespace {

TEST(EngineGpuTest, TheSystemDefaultSetsNothing) {
    // The user cannot select a GPU yet: the engine inherits the GUI's environment unchanged.
    EXPECT_TRUE(EngineGpuEnvironment(GpuPreference::kSystemDefault, OperatingSystem::kLinux).empty());
    EXPECT_TRUE(EngineGpuEnvironment(GpuPreference::kSystemDefault, OperatingSystem::kWindows).empty());
}

TEST(EngineGpuTest, TheDedicatedGpuOnLinuxUsesPrimeRenderOffload) {
    const std::vector<EnvironmentVariable> expected {{"__NV_PRIME_RENDER_OFFLOAD", "1"}, {"__GLX_VENDOR_LIBRARY_NAME", "nvidia"}, {"__VK_LAYER_NV_optimus", "NVIDIA_only"}};
    EXPECT_EQ(EngineGpuEnvironment(GpuPreference::kDedicated, OperatingSystem::kLinux), expected);
}

TEST(EngineGpuTest, TheIntegratedGpuOnLinuxSetsNothing) { EXPECT_TRUE(EngineGpuEnvironment(GpuPreference::kIntegrated, OperatingSystem::kLinux).empty()); }

TEST(EngineGpuTest, WindowsDecidesByTheExportsOfTheEngine) {
    // NvOptimusEnablement in vecosim-cli.exe; no variables.
    EXPECT_TRUE(EngineGpuEnvironment(GpuPreference::kDedicated, OperatingSystem::kWindows).empty());
    EXPECT_TRUE(EngineGpuEnvironment(GpuPreference::kIntegrated, OperatingSystem::kWindows).empty());
}

}  // namespace
}  // namespace vecosim::platform
