// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_PATHS_H_
#define VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_PATHS_H_

#include <filesystem>
#include <string>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/// Number of faces of a cube map.
inline constexpr int kCubeMapFaces = 6;

/// Number of mip levels stored for the specular pre-filtered cube map (roughness 0 to 1).
inline constexpr int kPrefilterMipLevels = 5;

/// File name of the KTX2 irradiance cube map within a sky directory.
inline constexpr const char* kIrradianceKtxFileName = "irradiance.ktx2";

/// File name of the KTX2 specular pre-filtered cube map within a sky directory.
inline constexpr const char* kSpecularKtxFileName = "specular.ktx2";

/**
 * @brief The layout of the sky assets on disk.
 *
 * @code
 *   <sky root>/clear/irradiance.ktx2             6 faces, RGBA16F, ZSTD supercompression
 *   <sky root>/clear/specular.ktx2               6 faces x kPrefilterMipLevels mips, RGBA16F, ZSTD supercompression
 *   <sky root>/partially_cloudy/...
 *   <sky root>/fully_clouded/...
 * @endcode
 *
 * @param sky_type A sky.
 * @return The name of its directory below the sky root, e.g. "partially_cloudy".
 */
std::string SkyDirectoryName(SkyType sky_type);

/**
 * @param sky_root The directory containing one directory per sky.
 * @param sky_type A sky.
 * @return The directory of the sky, e.g. "<sky_root>/clear".
 */
std::filesystem::path SkyDirectory(const std::filesystem::path& sky_root, SkyType sky_type);

/**
 * @param sky_directory The directory of one sky, see SkyDirectory().
 * @return The path of its irradiance cube map, "<sky_directory>/irradiance.ktx2".
 */
std::filesystem::path IrradianceKtxPath(const std::filesystem::path& sky_directory);

/**
 * @param sky_directory The directory of one sky, see SkyDirectory().
 * @return The path of its specular pre-filtered cube map, "<sky_directory>/specular.ktx2".
 */
std::filesystem::path SpecularKtxPath(const std::filesystem::path& sky_directory);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_PATHS_H_
