// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/model_textures.h"

#include <algorithm>
#include <utility>

namespace vecosim::render {

ModelTextures::ModelTextures(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader,
                             std::shared_ptr<const texture::CompressedImages> compressed_images)
    : model_(std::move(model)), uploader_(std::move(uploader)), compressed_images_(std::move(compressed_images)) {}

ModelTextures::~ModelTextures() {
    for (const auto& [source, texture] : textures_by_source_) {
        uploader_->DeleteTexture(texture);
    }
}

int ModelTextures::UploadNext(const int budget) {
    int uploads = 0;
    while (uploads < budget && next_texture_ < model_->textures.size()) {
        if (ProcessTexture(model_->textures[next_texture_])) {
            ++uploads;
        }
        ++next_texture_;
    }
    return uploads;
}

void ModelTextures::UploadAll() {
    while (next_texture_ < model_->textures.size()) {
        ProcessTexture(model_->textures[next_texture_]);
        ++next_texture_;
    }
}

bool ModelTextures::IsComplete() const { return next_texture_ >= model_->textures.size(); }

std::size_t ModelTextures::PendingCount() const { return IsComplete() ? 0 : model_->textures.size() - next_texture_; }

GLuint ModelTextures::TextureForImage(const int image_source) const {
    const auto texture = textures_by_source_.find(image_source);
    return texture == textures_by_source_.end() ? 0 : texture->second;
}

bool ModelTextures::IsUnavailable(const int image_source) const {
    return std::find(unavailable_sources_.begin(), unavailable_sources_.end(), image_source) != unavailable_sources_.end();
}

void ModelTextures::MarkUnavailable(const int image_source, const std::string& reason) {
    unavailable_sources_.push_back(image_source);
    warnings_.push_back("image " + std::to_string(image_source) + " " + reason + "; a neutral texture is used instead");
}

const texture::CompressedTexture* ModelTextures::CompressedImage(const int image_source) const {
    if (compressed_images_ == nullptr || image_source < 0 || static_cast<std::size_t>(image_source) >= compressed_images_->size()) {
        return nullptr;
    }
    const auto& compressed = (*compressed_images_)[static_cast<std::size_t>(image_source)];
    return compressed ? &*compressed : nullptr;
}

bool ModelTextures::ProcessTexture(const tinygltf::Texture& texture) {
    const int source = texture.source;
    if (source < 0 || textures_by_source_.count(source) > 0 || IsUnavailable(source)) {
        return false;
    }
    if (static_cast<std::size_t>(source) >= model_->images.size()) {
        MarkUnavailable(source, "does not exist");
        return false;
    }
    const TextureSampling sampling = SamplingFor(*model_, texture);
    if (const texture::CompressedTexture* compressed = CompressedImage(source)) {
        const GLuint name = uploader_->CreateCompressedTexture(*compressed, sampling);
        if (name == 0) {
            // The decoded pixels were released after compression, so there is nothing to fall back to.
            MarkUnavailable(source, "could not be uploaded to the GPU (block compression not supported, too large or out of video memory)");
            return false;
        }
        textures_by_source_.emplace(source, name);
        return true;
    }
    const auto& image = model_->images[static_cast<std::size_t>(source)];
    const auto format = UploadFormatFor(image);
    if (!format) {
        MarkUnavailable(source, "has no usable pixel data (not decoded, truncated or of an unsupported format)");
        return false;
    }
    const GLuint name = uploader_->CreateTexture(image, *format, sampling);
    if (name == 0) {
        MarkUnavailable(source, "could not be uploaded to the GPU (too large or out of video memory)");
        return false;
    }
    textures_by_source_.emplace(source, name);
    return true;
}

}  // namespace vecosim::render
