// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/cube_map_image.h"

#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <ktx.h>

#include "render/environment_map/sky_paths.h"

namespace vecosim::render {

namespace {

/// VK_FORMAT_R16G16B16A16_SFLOAT, the format of the sky assets.
constexpr ktx_uint32_t kVkFormatRgba16Float = 97;
/// Largest decompressed cube map that is loaded; the sky maps are about 50 MB.
constexpr std::uint64_t kMaxImageBytes = 512ULL * 1024 * 1024;

// Bytes of all faces and mip levels of a validated RGBA16F cube map.
std::uint64_t ExpectedImageBytes(const ktx_uint32_t edge, const ktx_uint32_t levels) {
    std::uint64_t total = 0;
    for (ktx_uint32_t level = 0; level < levels && (edge >> level) > 0; ++level) {
        const std::uint64_t level_edge = edge >> level;
        total += level_edge * level_edge * CubeMapImage::kBytesPerTexel * kCubeMapFaces;
    }
    return total;
}

struct KtxTextureDeleter {
    void operator()(ktxTexture2* texture) const { ktxTexture2_Destroy(texture); }
};

using UniqueKtxTexture = std::unique_ptr<ktxTexture2, KtxTextureDeleter>;

void SetError(std::string* error, const std::filesystem::path& path, const std::string& message) {
    if (error != nullptr) {
        *error = "cannot load the cube map \"" + path.string() + "\": " + message;
    }
}

/// Checks the header fields; returns an empty string if the texture is a supported cube map.
std::string ValidateHeader(const ktxTexture2& texture) {
    if (texture.isCubemap == KTX_FALSE || texture.numFaces != static_cast<ktx_uint32_t>(kCubeMapFaces)) {
        return "the file is not a cube map";
    }
    if (texture.isArray != KTX_FALSE || texture.numLayers != 1 || texture.baseDepth > 1) {
        return "cube map arrays and 3D textures are not supported";
    }
    if (texture.vkFormat != kVkFormatRgba16Float) {
        return "unsupported format " + std::to_string(texture.vkFormat) + ", expected RGBA16F (VK_FORMAT_R16G16B16A16_SFLOAT)";
    }
    if (texture.baseWidth == 0 || texture.baseWidth != texture.baseHeight || texture.baseWidth > static_cast<ktx_uint32_t>(CubeMapImage::kMaxSize)) {
        return "the faces must be square with an edge of 1 to " + std::to_string(CubeMapImage::kMaxSize) + " texels";
    }
    if (texture.numLevels == 0 || (texture.baseWidth >> (texture.numLevels - 1)) == 0) {
        return "invalid number of mip levels " + std::to_string(texture.numLevels);
    }
    return {};
}

}  // namespace

CubeMapImage::CubeMapImage(const int size, const int levels, std::vector<std::uint8_t> data, std::vector<std::size_t> face_offsets)
    : size_(size), levels_(levels), data_(std::move(data)), face_offsets_(std::move(face_offsets)) {}

std::optional<CubeMapImage> CubeMapImage::LoadKtx2(const std::filesystem::path& path, std::string* error) {
    std::error_code file_error;
    if (!std::filesystem::is_regular_file(path, file_error)) {
        SetError(error, path, "the file does not exist");
        return std::nullopt;
    }
    // Only the header is read first: image data is loaded (and decompressed) after the header passed validation, so a
    // damaged file cannot request a huge allocation.
    ktxTexture2* raw_texture = nullptr;
    const KTX_error_code result = ktxTexture2_CreateFromNamedFile(path.string().c_str(), KTX_TEXTURE_CREATE_NO_FLAGS, &raw_texture);
    const UniqueKtxTexture texture(raw_texture);
    if (result != KTX_SUCCESS || texture == nullptr) {
        SetError(error, path, std::string("not a valid KTX2 file (") + ktxErrorString(result) + ")");
        return std::nullopt;
    }
    if (const std::string problem = ValidateHeader(*texture); !problem.empty()) {
        SetError(error, path, problem);
        return std::nullopt;
    }
    if (ExpectedImageBytes(texture->baseWidth, texture->numLevels) > kMaxImageBytes) {
        SetError(error, path, "the image data is too large");
        return std::nullopt;
    }

    auto* base = reinterpret_cast<ktxTexture*>(texture.get());  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): libktx base class, as its ktxTexture() macro
    if (const KTX_error_code load_result = ktxTexture_LoadImageData(base, nullptr, 0); load_result != KTX_SUCCESS) {
        SetError(error, path, std::string("the image data cannot be read (") + ktxErrorString(load_result) + ")");
        return std::nullopt;
    }
    const auto size = static_cast<int>(texture->baseWidth);
    const auto levels = static_cast<int>(texture->numLevels);
    const ktx_uint8_t* data = ktxTexture_GetData(base);
    const ktx_size_t data_size = ktxTexture_GetDataSize(base);
    std::vector<std::size_t> face_offsets;
    face_offsets.reserve(static_cast<std::size_t>(levels) * kCubeMapFaces);
    for (int level = 0; level < levels; ++level) {
        const auto level_size = static_cast<std::size_t>(size >> level);
        const std::size_t face_bytes = level_size * level_size * kBytesPerTexel;
        if (ktxTexture_GetImageSize(base, static_cast<ktx_uint32_t>(level)) != face_bytes) {
            SetError(error, path, "unexpected size of mip level " + std::to_string(level));
            return std::nullopt;
        }
        for (int face = 0; face < kCubeMapFaces; ++face) {
            ktx_size_t offset = 0;
            if (ktxTexture_GetImageOffset(base, static_cast<ktx_uint32_t>(level), 0, static_cast<ktx_uint32_t>(face), &offset) != KTX_SUCCESS || data == nullptr ||
                offset > data_size || data_size - offset < face_bytes) {
                SetError(error, path, "the image data of mip level " + std::to_string(level) + " is incomplete");
                return std::nullopt;
            }
            face_offsets.push_back(offset);
        }
    }
    return CubeMapImage(size, levels, std::vector<std::uint8_t>(data, data + data_size),
                        std::move(face_offsets));  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): libktx buffer
}

int CubeMapImage::LevelSize(const int level) const { return level >= 0 && level < levels_ ? size_ >> level : 0; }

std::size_t CubeMapImage::FaceBytes(const int level) const {
    const auto edge = static_cast<std::size_t>(LevelSize(level));
    return edge * edge * kBytesPerTexel;
}

const std::uint8_t* CubeMapImage::FaceData(const int level, const int face) const {
    if (level < 0 || level >= levels_ || face < 0 || face >= kCubeMapFaces) {
        throw std::out_of_range("cube map level " + std::to_string(level) + " or face " + std::to_string(face) + " out of range");
    }
    return &data_.at(face_offsets_.at((static_cast<std::size_t>(level) * kCubeMapFaces) + static_cast<std::size_t>(face)));
}

}  // namespace vecosim::render
