// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_GPU_MODEL_EVICTION_H_
#define VECOSIM_VISUALIZATION_GPU_MODEL_EVICTION_H_

#include <cstdint>

namespace vecosim::visualization {

/**
 * @brief Decides whether the GPU copy of a model is deleted.
 *
 * A GPU copy is deleted when it has not been drawn for a while, and at once when nobody but the GPU cache holds its
 * model any more: the asset loader dropped the model (e.g. its files changed and it was loaded again, or no session
 * needs it), and no scene uses it. The GPU cache holds the model once in its entry and, while it has a GPU copy, once
 * more for that copy (the copy's glTF data is part of the model).
 *
 * @param frames_since_use Frames rendered since the model was last drawn.
 * @param idle_frames Most frames a model may go without being drawn.
 * @param model_use_count `use_count()` of the model's shared pointer in the GPU cache entry.
 * @param has_gpu_model True if the entry has a GPU copy (false for models with nothing to draw).
 * @return True if the entry is deleted.
 */
bool ShouldEvictGpuModel(std::uint64_t frames_since_use, std::uint64_t idle_frames, long model_use_count, bool has_gpu_model);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_GPU_MODEL_EVICTION_H_
