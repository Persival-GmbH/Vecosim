// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_GLTF_FILE_LOADER_H_
#define VECOSIM_ASSETS_GLTF_FILE_LOADER_H_

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "assets/gltf_model.h"

namespace vecosim::assets {

/**
 * @brief Result of loading a glTF file.
 */
struct GltfLoadResult {
    std::optional<tinygltf::Model> model;  ///< The model; no value if loading failed.
    std::string error;                     ///< Why loading failed; empty on success.
    std::string warning;                   ///< Warnings of the parser; may be set also on success.
};

/**
 * @brief Loads a `.gltf` or `.glb` file into a CPU-side model.
 *
 * External buffers and images are resolved relative to the file. Images are decoded (stb_image) into
 * `tinygltf::Image::image`, expanded to 4 components (RGBA), with 8 or 16 bits per component. Blocking; call it on
 * a worker thread. Thread-safe.
 *
 * @param path The glTF file; the extension (case-insensitive) selects the text or binary format.
 * @return The model or the error.
 */
GltfLoadResult LoadGltfFile(const std::filesystem::path& path);

/**
 * @brief Lists the external files a loaded glTF model was read from: its buffers and images given by URI.
 *
 * Embedded data (data URIs, the binary chunk of a `.glb`, images in buffer views) is left out. The URIs are decoded
 * (e.g. `%20`) and resolved relative to the glTF file, as LoadGltfFile() does.
 *
 * @param model The loaded model.
 * @param gltf_file The `.gltf` or `.glb` file it was loaded from.
 * @return The files, each once, in the order buffers then images.
 */
std::vector<std::filesystem::path> GltfExternalFiles(const tinygltf::Model& model, const std::filesystem::path& gltf_file);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_GLTF_FILE_LOADER_H_
