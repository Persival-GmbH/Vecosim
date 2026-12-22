// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_TEXTURES_MODEL_TEXTURES_H_
#define VECOSIM_RENDER_TEXTURES_MODEL_TEXTURES_H_

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <tiny_gltf.h>

#include "render/textures/texture_uploader.h"
#include "texture/block_compression.h"

namespace vecosim::render {

/**
 * @brief The OpenGL textures of one glTF model, uploaded all at once or in budgeted steps.
 *
 * Textures are keyed by their image source index; a source referenced by several glTF textures is uploaded once,
 * with the sampler of the first texture referencing it. An image with a block-compressed texture is uploaded from
 * that (a copy only); the others from their decoded pixels. Images without usable data are marked unavailable instead
 * of being uploaded, so materials fall back to a neutral texture.
 *
 * Owns its textures and deletes them through the uploader on destruction, so the OpenGL context must be current
 * then. The model's decoded images are only read, never released.
 */
class ModelTextures {
   public:
    /**
     * @brief Plans the uploads; nothing is uploaded yet.
     * @param model The model; must not be null.
     * @param uploader Creates and deletes the textures; must not be null.
     * @param compressed_images Block-compressed texture of each image (by image index), or null if there are none.
     */
    ModelTextures(std::shared_ptr<const tinygltf::Model> model, std::shared_ptr<TextureUploader> uploader,
                  std::shared_ptr<const texture::CompressedImages> compressed_images = nullptr);

    ~ModelTextures();
    ModelTextures(const ModelTextures&) = delete;
    ModelTextures& operator=(const ModelTextures&) = delete;
    ModelTextures(ModelTextures&&) = delete;
    ModelTextures& operator=(ModelTextures&&) = delete;

    /**
     * @brief Processes pending textures until @p budget textures have been uploaded or none are left.
     *
     * Skipping an already uploaded source or an unusable image does not count against the budget.
     *
     * @param budget Maximum number of uploads; values below 1 upload nothing.
     * @return The number of textures uploaded.
     */
    int UploadNext(int budget);

    /// @brief Uploads all pending textures (loading a single model without a budget).
    void UploadAll();

    /// @return True if no texture is pending anymore.
    [[nodiscard]] bool IsComplete() const;

    /// @return The number of glTF textures not processed yet.
    [[nodiscard]] std::size_t PendingCount() const;

    /**
     * @param image_source Index of a glTF image.
     * @return Its texture name, or 0 if it is not uploaded (yet) or unavailable.
     */
    [[nodiscard]] GLuint TextureForImage(int image_source) const;

    /**
     * @param image_source Index of a glTF image.
     * @return True if the image has no usable pixel data and will never get a texture.
     */
    [[nodiscard]] bool IsUnavailable(int image_source) const;

    /// @return One message per image that could not be uploaded (missing, undecodable or rejected by OpenGL).
    [[nodiscard]] const std::vector<std::string>& Warnings() const { return warnings_; }

   private:
    void MarkUnavailable(int image_source, const std::string& reason);

    /// Processes one glTF texture; returns true if it caused an upload.
    bool ProcessTexture(const tinygltf::Texture& texture);

    /// The compressed texture of an image, or null if there is none.
    [[nodiscard]] const texture::CompressedTexture* CompressedImage(int image_source) const;

    std::shared_ptr<const tinygltf::Model> model_;
    std::shared_ptr<TextureUploader> uploader_;
    std::shared_ptr<const texture::CompressedImages> compressed_images_;
    std::size_t next_texture_ = 0;
    std::map<int, GLuint> textures_by_source_;
    std::vector<int> unavailable_sources_;
    std::vector<std::string> warnings_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_TEXTURES_MODEL_TEXTURES_H_
