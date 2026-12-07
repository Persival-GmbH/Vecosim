// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_ENVIRONMENT_MAP_CUBE_MAP_IMAGE_H_
#define VECOSIM_RENDER_ENVIRONMENT_MAP_CUBE_MAP_IMAGE_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vecosim::render {

/**
 * @brief A high dynamic range cube map with mip levels in CPU memory, read from a KTX2 file.
 *
 * Only the format of the sky assets is accepted: a cube map (6 faces, no array layers) of square RGBA16F texels
 * (VK_FORMAT_R16G16B16A16_SFLOAT), optionally ZSTD or zlib supercompressed. No OpenGL is involved, so the data can be
 * checked in unit tests and uploaded by the caller.
 */
class CubeMapImage {
   public:
    /// Bytes per texel of the RGBA16F format.
    static constexpr std::size_t kBytesPerTexel = 8;

    /// Largest accepted edge length of mip level 0, in texels.
    static constexpr int kMaxSize = 16384;

    /**
     * @brief Reads and decompresses a KTX2 cube map.
     * @param path The KTX2 file.
     * @param error Receives the reason (with the path) if the file is missing, unreadable or not a supported cube map;
     *   may be nullptr.
     * @return The image, or no value on failure.
     */
    static std::optional<CubeMapImage> LoadKtx2(const std::filesystem::path& path, std::string* error);

    /// @return Edge length of mip level 0 in texels.
    [[nodiscard]] int Size() const { return size_; }

    /// @return Number of mip levels, at least 1.
    [[nodiscard]] int Levels() const { return levels_; }

    /**
     * @param level A mip level in [0, Levels()).
     * @return Edge length of the level in texels.
     */
    [[nodiscard]] int LevelSize(int level) const;

    /**
     * @param level A mip level in [0, Levels()).
     * @return Size of one face of the level in bytes.
     */
    [[nodiscard]] std::size_t FaceBytes(int level) const;

    /**
     * @brief The texels of one face, row by row, as RGBA16F.
     * @param level A mip level in [0, Levels()).
     * @param face A face in OpenGL order (+x, -x, +y, -y, +z, -z), 0 to 5.
     * @return Pointer to FaceBytes(level) bytes.
     * @throws std::out_of_range If the level or the face is out of range.
     */
    [[nodiscard]] const std::uint8_t* FaceData(int level, int face) const;

   private:
    CubeMapImage(int size, int levels, std::vector<std::uint8_t> data, std::vector<std::size_t> face_offsets);

    int size_;
    int levels_;
    std::vector<std::uint8_t> data_;
    std::vector<std::size_t> face_offsets_;  ///< Offset of each face in data_, index level * 6 + face.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_ENVIRONMENT_MAP_CUBE_MAP_IMAGE_H_
