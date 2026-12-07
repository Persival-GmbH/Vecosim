// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_paths.h"

namespace vecosim::render {

std::string SkyDirectoryName(const SkyType sky_type) {
    switch (sky_type) {
        case SkyType::kClear:
            return "clear";
        case SkyType::kPartiallyCloudy:
            return "partially_cloudy";
        case SkyType::kFullyClouded:
            return "fully_clouded";
    }
    return "clear";
}

std::filesystem::path SkyDirectory(const std::filesystem::path& sky_root, const SkyType sky_type) { return sky_root / SkyDirectoryName(sky_type); }

std::filesystem::path IrradianceKtxPath(const std::filesystem::path& sky_directory) { return sky_directory / kIrradianceKtxFileName; }

std::filesystem::path SpecularKtxPath(const std::filesystem::path& sky_directory) { return sky_directory / kSpecularKtxFileName; }

}  // namespace vecosim::render
