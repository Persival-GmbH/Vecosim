// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_ENGINE_GPU_H_
#define VECOSIM_PLATFORM_ENGINE_GPU_H_

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vecosim::platform {

/// Which GPU Vecosim prefers on systems with several GPUs; the engine follows the GUI's choice.
enum class GpuPreference : std::uint8_t {
    kSystemDefault,  ///< Leave the choice to the system and the environment Vecosim was started with.
    kDedicated,      ///< Prefer the dedicated (NVIDIA) GPU.
    kIntegrated,     ///< Prefer the integrated GPU.
};

/// An operating system whose GPU selection differs.
enum class OperatingSystem : std::uint8_t {
    kLinux,    ///< Linux.
    kWindows,  ///< Windows.
};

/// @return The operating system this build runs on.
constexpr OperatingSystem CurrentOperatingSystem() {
#ifdef _WIN32
    return OperatingSystem::kWindows;
#else
    return OperatingSystem::kLinux;
#endif
}

/// An environment variable and its value.
using EnvironmentVariable = std::pair<std::string, std::string>;

/**
 * @brief The environment variables that make the engine process use the preferred GPU.
 *
 * - Linux, dedicated: NVIDIA PRIME render offload (`__NV_PRIME_RENDER_OFFLOAD=1`, `__GLX_VENDOR_LIBRARY_NAME=nvidia`,
 *   `__VK_LAYER_NV_optimus=NVIDIA_only`), so OpenGL and Vulkan FMUs render on the NVIDIA GPU.
 * - Linux, integrated, and the system default: nothing; the engine inherits the GUI's environment, so offload variables
 *   set for the GUI apply to the engine as well.
 * - Windows: nothing; the `NvOptimusEnablement` and `AmdPowerXpressRequestHighPerformance` exports of `vecosim-cli.exe`
 *   decide.
 *
 * The user cannot select a GPU yet, so the GUI passes kSystemDefault until it is.
 *
 * @param preference The preferred GPU.
 * @param system The operating system; the current one by default.
 * @return The variables to set for the engine; empty if nothing needs to be set.
 */
std::vector<EnvironmentVariable> EngineGpuEnvironment(GpuPreference preference, OperatingSystem system = CurrentOperatingSystem());

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_ENGINE_GPU_H_
