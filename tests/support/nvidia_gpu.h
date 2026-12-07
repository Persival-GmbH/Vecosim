// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_NVIDIA_GPU_H_
#define VECOSIM_TESTS_SUPPORT_NVIDIA_GPU_H_

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace vecosim::test {

/**
 * @brief Tells whether the NVIDIA driver sees a GPU, which the bundled lidar model needs for CUDA and OptiX, and
 * CUDA_VISIBLE_DEVICES does not hide it (empty or -1). Tests on the GPU are skipped otherwise, so they never fail in CI.
 * @return True if a run on the GPU is possible.
 */
inline bool HasNvidiaGpu() {
    const char* visible_devices = std::getenv("CUDA_VISIBLE_DEVICES");  // NOLINT(concurrency-mt-unsafe): read before any thread starts
    if (visible_devices != nullptr && (std::string(visible_devices).empty() || std::string(visible_devices) == "-1")) {
        return false;
    }
#ifdef _WIN32
    // The NVIDIA driver's CUDA library, asked for its devices (cuInit, cuDeviceGetCount; CUDA_SUCCESS is 0).
    HMODULE cuda = LoadLibraryW(L"nvcuda.dll");
    if (cuda == nullptr) {
        return false;
    }
    using CuInit = int(__stdcall*)(unsigned int);
    using CuDeviceGetCount = int(__stdcall*)(int*);
    // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast): GetProcAddress returns untyped function pointers
    const auto cu_init = reinterpret_cast<CuInit>(GetProcAddress(cuda, "cuInit"));
    const auto cu_device_get_count = reinterpret_cast<CuDeviceGetCount>(GetProcAddress(cuda, "cuDeviceGetCount"));
    // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
    int count = 0;
    const bool found = cu_init != nullptr && cu_device_get_count != nullptr && cu_init(0) == 0 && cu_device_get_count(&count) == 0 && count > 0;
    FreeLibrary(cuda);
    return found;
#else
    std::error_code error;
    const std::filesystem::path gpus("/proc/driver/nvidia/gpus");
    if (!std::filesystem::is_directory(gpus, error)) {
        return false;
    }
    return std::filesystem::directory_iterator(gpus, error) != std::filesystem::directory_iterator();
#endif
}

/**
 * @brief Returns the environment variable that hides every GPU from CUDA, for a run without GPU. Windows drops a
 * variable with an empty value, so it gets "-1" there, which CUDA does not accept as a device either.
 * @return "NAME=value".
 */
inline std::string NoGpuVariable() {
#ifdef _WIN32
    return "CUDA_VISIBLE_DEVICES=-1";
#else
    return "CUDA_VISIBLE_DEVICES=";
#endif
}

/**
 * @brief Returns the environment of a vecosim-cli run on the GPU. Under AddressSanitizer, CUDA needs the shadow gap
 * unprotected, and the model and NVIDIA's libraries keep allocations until the process exits (suppressed by the given
 * LeakSanitizer suppressions).
 * @param lsan_suppressions The suppressions file, tests/bundled/lidar_lsan_suppressions.txt.
 * @return The variables, "NAME=value".
 */
inline std::vector<std::string> GpuRunVariables([[maybe_unused]] const std::string& lsan_suppressions) {
#if defined(__SANITIZE_ADDRESS__)
    return {"ASAN_OPTIONS=protect_shadow_gap=0", "LSAN_OPTIONS=suppressions=" + lsan_suppressions};
#else
    return {};
#endif
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_NVIDIA_GPU_H_
