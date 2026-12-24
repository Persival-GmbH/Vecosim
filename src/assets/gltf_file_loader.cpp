// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_file_loader.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <exception>
#include <functional>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace vecosim::assets {

namespace {

/// True for URIs that carry their data inline instead of naming a file.
bool IsDataUri(const std::string& uri) { return std::string_view(uri).substr(0, 5) == "data:"; }

// Runs work(0) ... work(count - 1) on up to one thread per core and waits for all of them.
void ParallelFor(const std::size_t count, const std::function<void(std::size_t)>& work) {
    const std::size_t thread_count = std::min<std::size_t>(count, std::max(1U, std::thread::hardware_concurrency()));
    if (thread_count <= 1) {
        for (std::size_t i = 0; i < count; ++i) {
            work(i);
        }
        return;
    }
    std::atomic<std::size_t> next {0};
    const auto run = [&next, count, &work] {
        for (std::size_t i = next++; i < count; i = next++) {
            work(i);
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(thread_count - 1);
    for (std::size_t i = 1; i < thread_count; ++i) {
        try {
            threads.emplace_back(run);
        } catch (const std::system_error&) {  // no more threads available: the threads started so far do the rest
            break;
        }
    }
    run();
    for (auto& thread : threads) {
        thread.join();
    }
}

// Decodes one image from its file bytes and, for 8-bit images, compresses it and releases the decoded pixels.
// Returns false with the decoder's message if the image cannot be decoded.
// The file bytes are released as soon as they are decoded, and the decoded pixels once they are compressed, which
// keeps the peak memory of large environments low.
bool DecodeAndCompress(tinygltf::Image* image, const int index, std::vector<unsigned char>* encoded, std::optional<texture::CompressedTexture>* compressed, std::string* error,
                       std::string* warning) {
    const bool decoded = tinygltf::LoadImageData(image, index, error, warning, 0, 0, encoded->data(), static_cast<int>(encoded->size()), nullptr);
    std::vector<unsigned char>().swap(*encoded);
    if (!decoded) {
        return false;
    }
    if (image->pixel_type != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
        return true;  // 16-bit images are uploaded as they are
    }
    std::optional<texture::RgbaImage> rgba;
    if (image->component == 4 && image->width > 0 && image->height > 0 &&
        image->image.size() == static_cast<std::size_t>(image->width) * static_cast<std::size_t>(image->height) * texture::kRgbaBytes) {
        rgba = texture::RgbaImage {image->width, image->height, std::move(image->image)};  // tinygltf decodes to RGBA: no copy
    } else {
        rgba = texture::ExpandToRgba(image->image, image->width, image->height, image->component);
    }
    if (!rgba) {
        return true;  // left to the renderer, which reports the image as unusable
    }
    std::vector<unsigned char>().swap(image->image);
    *compressed = texture::CompressWithMipmaps(std::move(*rgba));
    return true;
}

// Decodes and compresses the images whose file bytes the loader collected, all in parallel. Images without bytes
// (e.g. a missing external file, which tinygltf only warns about) stay empty.
bool DecodeImages(tinygltf::Model* model, std::vector<std::vector<unsigned char>>* encoded_images, GltfLoadResult* result) {
    const std::size_t count = model->images.size();
    result->compressed_images.resize(count);
    std::vector<std::string> errors(count);
    std::vector<std::string> warnings(count);
    std::vector<std::uint8_t> failed(count, 0);
    ParallelFor(count, [&](const std::size_t i) {
        std::vector<unsigned char>& encoded = (*encoded_images)[i];
        if (encoded.empty()) {
            return;
        }
        try {
            const bool decoded = DecodeAndCompress(&model->images[i], static_cast<int>(i), &encoded, &result->compressed_images[i], &errors[i], &warnings[i]);
            failed[i] = decoded ? 0 : 1;
        } catch (const std::exception& exception) {  // e.g. out of memory; must not escape the thread
            errors[i] = "Image " + std::to_string(i) + " could not be decoded: " + exception.what() + "\n";
            failed[i] = 1;
        }
    });
    for (std::size_t i = 0; i < count; ++i) {
        result->warning += warnings[i];
        if (failed[i] != 0) {
            result->error += errors[i];
        }
    }
    return std::none_of(failed.begin(), failed.end(), [](const std::uint8_t value) { return value != 0; });
}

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
    // tinygltf would decode the images one after another while parsing; collect their file bytes instead and decode
    // them in parallel afterwards. tinygltf calls this on the calling thread.
    std::vector<std::vector<unsigned char>> encoded_images;
    loader.SetImageLoader(
        [&encoded_images](tinygltf::Image* /*image*/, const int index, std::string* /*error*/, std::string* /*warning*/, int /*width*/, int /*height*/, const unsigned char* bytes,
                          const int size, void* /*user_data*/) {
            if (index < 0 || size <= 0) {
                return false;
            }
            const auto slot = static_cast<std::size_t>(index);
            encoded_images.resize(std::max(encoded_images.size(), slot + 1));
            encoded_images[slot].assign(bytes, bytes + size);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): size bytes from tinygltf
            return true;
        },
        nullptr);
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
    encoded_images.resize(model.images.size());
    if (!DecodeImages(&model, &encoded_images, &result)) {
        result.compressed_images.clear();
        return result;
    }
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
