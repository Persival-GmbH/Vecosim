// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_RENDER_TEXTURES_FAKE_TEXTURE_UPLOADER_H_
#define VECOSIM_TESTS_RENDER_TEXTURES_FAKE_TEXTURE_UPLOADER_H_

#include <vector>

#include "render/textures/texture_uploader.h"

namespace vecosim::render::test_support {

/**
 * @brief Texture uploader without OpenGL: hands out increasing texture names and records what happens.
 */
class FakeTextureUploader final : public TextureUploader {
   public:
    /// First texture name handed out.
    static constexpr GLuint kFirstName = 100;

    GLuint CreateTexture(const tinygltf::Image& image, const ImageUploadFormat& /*format*/, const TextureSampling& sampling) override {
        if (fail_uploads) {
            return 0;
        }
        uploaded_widths.push_back(image.width);
        samplings.push_back(sampling);
        return next_name_++;
    }

    GLuint CreateCompressedTexture(const texture::CompressedTexture& texture, const TextureSampling& sampling) override {
        if (fail_uploads || fail_compressed_uploads) {
            return 0;
        }
        compressed_widths.push_back(texture.levels.empty() ? 0 : texture.levels.front().width);
        samplings.push_back(sampling);
        return next_name_++;
    }

    void DeleteTexture(const GLuint texture) override { deleted.push_back(texture); }

    bool fail_uploads = false;               ///< True to make every upload fail.
    bool fail_compressed_uploads = false;    ///< True to make every compressed upload fail.
    std::vector<int> uploaded_widths;        ///< Width of every image uploaded from decoded pixels, in upload order.
    std::vector<int> compressed_widths;      ///< Width of every compressed texture uploaded, in upload order.
    std::vector<TextureSampling> samplings;  ///< Sampling of every upload.
    std::vector<GLuint> deleted;             ///< Deleted texture names.

   private:
    GLuint next_name_ = kFirstName;
};

/**
 * @brief A model with the given number of textures, each referencing its own valid 1x1 RGBA image whose width encodes
 * the image index plus one (so uploads can be told apart).
 */
inline std::shared_ptr<tinygltf::Model> MakeTexturedModel(const int texture_count) {
    auto model = std::make_shared<tinygltf::Model>();
    for (int i = 0; i < texture_count; ++i) {
        tinygltf::Image image;
        image.width = i + 1;
        image.height = 1;
        image.component = 4;
        image.bits = 8;
        image.pixel_type = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
        image.image.assign(static_cast<std::size_t>(image.width) * 4U, 255);
        model->images.push_back(image);
        tinygltf::Texture texture;
        texture.source = i;
        model->textures.push_back(texture);
    }
    return model;
}

}  // namespace vecosim::render::test_support

#endif  // VECOSIM_TESTS_RENDER_TEXTURES_FAKE_TEXTURE_UPLOADER_H_
