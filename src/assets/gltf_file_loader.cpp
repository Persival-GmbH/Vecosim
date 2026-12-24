// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_file_loader.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <system_error>
#include <utility>

namespace vecosim::assets {

namespace {

/// True for URIs that carry their data inline instead of naming a file.
bool IsDataUri(const std::string& uri) { return std::string_view(uri).substr(0, 5) == "data:"; }

}  // namespace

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

std::vector<std::filesystem::path> GltfExternalFiles(const tinygltf::Model& model, const std::filesystem::path& gltf_file) {
    std::vector<std::filesystem::path> files;
    const auto add = [&files, &gltf_file](const std::string& uri) {
        if (uri.empty() || IsDataUri(uri)) {
            return;
        }
        std::string decoded;
        if (!tinygltf::URIDecode(uri, &decoded, nullptr)) {
            decoded = uri;
        }
        auto file = (gltf_file.parent_path() / std::filesystem::u8path(decoded)).lexically_normal();
        if (std::find(files.begin(), files.end(), file) == files.end()) {
            files.push_back(std::move(file));
        }
    };
    for (const auto& buffer : model.buffers) {
        add(buffer.uri);
    }
    for (const auto& image : model.images) {
        add(image.uri);
    }
    return files;
}

}  // namespace vecosim::assets
