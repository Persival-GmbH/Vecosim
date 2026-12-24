// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/gpu_model_eviction.h"

namespace vecosim::visualization {

bool ShouldEvictGpuModel(const std::uint64_t frames_since_use, const std::uint64_t idle_frames, const long model_use_count, const bool has_gpu_model) {
    const long held_by_gpu_cache = has_gpu_model ? 2 : 1;
    return frames_since_use > idle_frames || model_use_count <= held_by_gpu_cache;
}

}  // namespace vecosim::visualization
