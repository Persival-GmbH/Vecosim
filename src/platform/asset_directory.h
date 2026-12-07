// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_ASSET_DIRECTORY_H_
#define VECOSIM_PLATFORM_ASSET_DIRECTORY_H_

#include <filesystem>
#include <vector>

namespace vecosim::platform {

/// Subfolder that identifies Vecosim's runtime asset folder.
constexpr const char* kAssetDirectoryMarker = "sky";

/**
 * @brief Returns the folders where Vecosim's runtime assets (e.g. sky lighting data) may be, in search order.
 *
 * - `<executable>/../share/vecosim/assets`: installed on Linux (`/usr/bin/vecosim`, `/usr/share/vecosim/assets`)
 * - `<executable>/assets`: installed on Windows (assets next to the executable)
 * - the source tree's `assets` folder, if known: development builds run from the build folder
 *
 * @param executable_directory Folder of the running executable.
 * @param source_asset_directory The source tree's `assets` folder; empty for release packages.
 * @return The candidate folders.
 */
std::vector<std::filesystem::path> AssetDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& source_asset_directory);

/**
 * @brief Finds Vecosim's runtime asset folder.
 * @param executable_directory Folder of the running executable.
 * @param source_asset_directory The source tree's `assets` folder; empty for release packages.
 * @return The first candidate of AssetDirectoryCandidates() that contains kAssetDirectoryMarker, or an empty path.
 */
std::filesystem::path FindAssetDirectory(const std::filesystem::path& executable_directory, const std::filesystem::path& source_asset_directory);

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_ASSET_DIRECTORY_H_
