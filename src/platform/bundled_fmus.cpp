// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/bundled_fmus.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>

namespace vecosim::platform {

namespace {

bool HasFmuExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension == ".fmu";
}

}  // namespace

std::vector<std::filesystem::path> BundledFmuDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_fmu_directory) {
    std::vector<std::filesystem::path> candidates {executable_directory.parent_path() / "share" / "vecosim" / "fmus", executable_directory / "fmus"};
    if (!build_tree_fmu_directory.empty()) {
        candidates.push_back(build_tree_fmu_directory);
    }
    return candidates;
}

std::vector<std::filesystem::path> FindBundledFmus(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_fmu_directory) {
    for (const auto& candidate : BundledFmuDirectoryCandidates(executable_directory, build_tree_fmu_directory)) {
        std::error_code error;
        if (!std::filesystem::is_directory(candidate, error)) {
            continue;
        }
        std::vector<std::filesystem::path> fmus;
        for (std::filesystem::directory_iterator entry(candidate, error), end; !error && entry != end; entry.increment(error)) {
            if (HasFmuExtension(entry->path()) && entry->is_regular_file(error)) {
                fmus.push_back(entry->path());
            }
        }
        std::sort(fmus.begin(), fmus.end());
        return fmus;
    }
    return {};
}

}  // namespace vecosim::platform
