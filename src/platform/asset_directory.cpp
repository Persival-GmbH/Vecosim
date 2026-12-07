// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/asset_directory.h"

#include <system_error>

namespace vecosim::platform {

std::vector<std::filesystem::path> AssetDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& source_asset_directory) {
    std::vector<std::filesystem::path> candidates {
        executable_directory.parent_path() / "share" / "vecosim" / "assets",
        executable_directory / "assets",
    };
    if (!source_asset_directory.empty()) {
        candidates.push_back(source_asset_directory);
    }
    return candidates;
}

std::filesystem::path FindAssetDirectory(const std::filesystem::path& executable_directory, const std::filesystem::path& source_asset_directory) {
    for (const auto& candidate : AssetDirectoryCandidates(executable_directory, source_asset_directory)) {
        // A folder named "assets" alone is not enough, e.g. the build tree has one next to the executable.
        std::error_code error;
        if (std::filesystem::is_directory(candidate / kAssetDirectoryMarker, error)) {
            return candidate;
        }
    }
    return {};
}

}  // namespace vecosim::platform
