// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/gpu_memory_info.h"

#include <algorithm>
#include <array>

#include <glad/glad.h>

#include "render/gl/gl_errors.h"

namespace vecosim::render {

namespace {

// glad was generated without extensions, so the enum values of the vendor extensions are defined here.
constexpr GLenum kGpuMemoryInfoCurrentAvailableVidmemNvx = 0x9049;  ///< GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX, one value in KiB.
constexpr GLenum kTextureFreeMemoryAti = 0x87FC;                    ///< GL_TEXTURE_FREE_MEMORY_ATI, four values; the first is the free KiB.

constexpr std::int64_t kBytesPerKibibyte = 1024;

}  // namespace

GpuMemoryQuery SelectGpuMemoryQuery(const std::vector<std::string>& extensions) {
    const auto supports = [&extensions](const char* name) { return std::find(extensions.begin(), extensions.end(), name) != extensions.end(); };
    if (supports("GL_NVX_gpu_memory_info")) {
        return GpuMemoryQuery::kNvx;
    }
    if (supports("GL_ATI_meminfo")) {
        return GpuMemoryQuery::kAti;
    }
    return GpuMemoryQuery::kNone;
}

std::optional<std::int64_t> GpuMemoryBytesFromKibibytes(const std::int64_t kibibytes) {
    if (kibibytes <= 0) {
        return std::nullopt;
    }
    return kibibytes * kBytesPerKibibyte;
}

std::vector<std::string> ContextExtensions() {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    std::vector<std::string> extensions;
    extensions.reserve(static_cast<std::size_t>(std::max(count, 0)));
    for (GLint index = 0; index < count; ++index) {
        const auto* name =
            reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index)));  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): GL string
        if (name != nullptr) {
            extensions.emplace_back(name);
        }
    }
    return extensions;
}

std::optional<std::int64_t> QueryAvailableGpuMemory(const GpuMemoryQuery query) {
    if (query == GpuMemoryQuery::kNone) {
        return std::nullopt;
    }
    // Room for the four values of the ATI query; the NVX query writes one.
    std::array<GLint, 4> values {};
    TakeGlErrors();  // only check the query below
    glGetIntegerv(query == GpuMemoryQuery::kNvx ? kGpuMemoryInfoCurrentAvailableVidmemNvx : kTextureFreeMemoryAti, values.data());
    if (!TakeGlErrors().empty()) {
        return std::nullopt;
    }
    return GpuMemoryBytesFromKibibytes(values[0]);
}

}  // namespace vecosim::render
