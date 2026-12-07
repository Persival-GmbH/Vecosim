// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_GPU_MEMORY_INFO_H_
#define VECOSIM_RENDER_GL_GPU_MEMORY_INFO_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vecosim::render {

/// How the available GPU memory can be queried; core OpenGL has no query for it.
enum class GpuMemoryQuery : std::uint8_t {
    kNone,  ///< No vendor extension; the available memory is unknown.
    kNvx,   ///< GL_NVX_gpu_memory_info (NVIDIA).
    kAti    ///< GL_ATI_meminfo (AMD).
};

/**
 * @brief Picks the memory query from the extensions of the context.
 * @param extensions The extension names, e.g. from glGetStringi(GL_EXTENSIONS, i).
 * @return kNvx if GL_NVX_gpu_memory_info is supported, else kAti if GL_ATI_meminfo is, else kNone.
 */
GpuMemoryQuery SelectGpuMemoryQuery(const std::vector<std::string>& extensions);

/**
 * @brief Converts the kibibytes the vendor extensions report into bytes.
 * @param kibibytes The value of the query; zero or negative means unknown.
 * @return The bytes, or no value for an unknown value.
 */
std::optional<std::int64_t> GpuMemoryBytesFromKibibytes(std::int64_t kibibytes);

/// @return The extension names of the current context. Requires a current OpenGL 3.0+ context.
std::vector<std::string> ContextExtensions();

/**
 * @brief Queries the GPU memory that is currently available. Requires a current OpenGL context that supports @p query.
 * @param query The query selected by SelectGpuMemoryQuery() for this context.
 * @return The available memory in bytes, or no value if it is unknown or the query fails.
 */
std::optional<std::int64_t> QueryAvailableGpuMemory(GpuMemoryQuery query);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_GPU_MEMORY_INFO_H_
