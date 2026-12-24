// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_GLTF_FILE_LOADER_H_
#define VECOSIM_ASSETS_GLTF_FILE_LOADER_H_

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "assets/gltf_model.h"
#include "texture/block_compression.h"

namespace vecosim::assets {

/**
 * @brief Result of loading a glTF file.
 */
struct GltfLoadResult {
    std::optional<tinygltf::Model> model;  ///< The model; no value if loading failed.
    std::string error;                     ///< Why loading failed; empty on success.
    std::string warning;                   ///< Warnings of the parser; may be set also on success.
    /// The block-compressed texture of each image (same indices as the model's images); no value for images that are
    /// kept uncompressed (16-bit images) or could not be loaded.
    texture::CompressedImages compressed_images;
};

/**
 * @brief Loads a `.gltf` or `.glb` file into a CPU-side model.
 *
 * External buffers and images are resolved relative to the file. Images are decoded (stb_image) and expanded to 4
 * components (RGBA), all images of the file in parallel. 8-bit images are then block-compressed with mipmaps into
 * GltfLoadResult::compressed_images, and their decoded pixels are released (`tinygltf::Image::image` is empty, while
 * width, height, component and bits describe the decoded image): a large environment holds gigabytes of decoded
 * pixels, and the renderer uploads only the compressed texture. 16-bit images keep their decoded pixels in
 * `tinygltf::Image::image`. An image that cannot be decoded makes the whole file fail, as with tinygltf's own decoding.
 * Blocking; call it on a worker thread. Thread-safe.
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
