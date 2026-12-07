// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/engine_gpu.h"

namespace vecosim::platform {

std::vector<EnvironmentVariable> EngineGpuEnvironment(const GpuPreference preference, const OperatingSystem system) {
    if (system != OperatingSystem::kLinux || preference != GpuPreference::kDedicated) {
        return {};
    }
    // NVIDIA PRIME render offload: GLX and EGL (the vendor library) and Vulkan (the Optimus layer).
    return {{"__NV_PRIME_RENDER_OFFLOAD", "1"}, {"__GLX_VENDOR_LIBRARY_NAME", "nvidia"}, {"__VK_LAYER_NV_optimus", "NVIDIA_only"}};
}

}  // namespace vecosim::platform
