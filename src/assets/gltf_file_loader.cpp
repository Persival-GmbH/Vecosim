// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_file_loader.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace vecosim::assets {

GltfLoadResult LoadGltfFile(const std::filesystem::path& path) {
    GltfLoadResult result;
    std::error_code file_error;
    if (!std::filesystem::is_regular_file(path, file_error)) {
        result.error = "The file does not exist.";
        return result;
    }

    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });

    tinygltf::TinyGLTF loader;
    tinygltf::Model model;
    bool loaded = false;
    if (extension == ".glb") {
        loaded = loader.LoadBinaryFromFile(&model, &result.error, &result.warning, path.u8string());
    } else if (extension == ".gltf") {
        loaded = loader.LoadASCIIFromFile(&model, &result.error, &result.warning, path.u8string());
    } else {
        result.error = "Unsupported file extension \"" + extension + "\"; expected .gltf or .glb.";
        return result;
    }

    if (!loaded) {
        if (result.error.empty()) {
            result.error = "The file is not a valid glTF file.";
        }
        return result;
    }
    result.error.clear();
    result.model = std::move(model);
    return result;
}

}  // namespace vecosim::assets
