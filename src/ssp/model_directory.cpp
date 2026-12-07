// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/model_directory.h"

#include <algorithm>
#include <system_error>

#include "ssp/ssd_paths.h"

namespace vecosim::ssp {

std::filesystem::path ModelBaseDirectory(const SsdDocument& document, const std::string_view component, const std::filesystem::path& ssd_directory) {
    const auto found = std::find_if(document.components.begin(), document.components.end(), [component](const SsdComponent& candidate) { return candidate.name == component; });
    if (found == document.components.end()) {
        return ssd_directory;
    }
    const SsdParameter* path_parameter = nullptr;
    for (const auto& parameter : found->parameters) {
        if (!parameter.is_path) {
            continue;
        }
        if (path_parameter != nullptr) {
            return ssd_directory;  // several: none of them is the obvious scenario
        }
        path_parameter = &parameter;
    }
    if (path_parameter == nullptr || path_parameter->value.empty()) {
        return ssd_directory;
    }
    const std::filesystem::path path = ToFilesystemPath(path_parameter->value);
    std::error_code error;
    return std::filesystem::is_directory(path, error) ? path : path.parent_path();
}

}  // namespace vecosim::ssp
