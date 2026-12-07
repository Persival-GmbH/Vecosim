// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/engine_executable.h"

#include <system_error>

namespace vecosim::platform {

namespace {

bool IsRegularFile(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

}  // namespace

std::filesystem::path EngineExecutableName() {
#ifdef _WIN32
    return "vecosim-cli.exe";
#else
    return "vecosim-cli";
#endif
}

std::vector<std::filesystem::path> EngineExecutableCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_engine) {
    std::vector<std::filesystem::path> candidates {
        executable_directory / EngineExecutableName(),
        executable_directory / "bin" / EngineExecutableName(),
    };
    if (!build_tree_engine.empty()) {
        candidates.push_back(build_tree_engine);
    }
    return candidates;
}

std::filesystem::path FindEngineExecutable(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_engine, const EnvironmentLookup& lookup) {
    const char* override_path = lookup ? lookup(kEngineVariable) : nullptr;
    if (override_path != nullptr && *override_path != '\0') {
        const std::filesystem::path engine = std::filesystem::u8path(override_path);
        return IsRegularFile(engine) ? engine : std::filesystem::path();
    }
    for (const auto& candidate : EngineExecutableCandidates(executable_directory, build_tree_engine)) {
        if (IsRegularFile(candidate)) {
            return candidate;
        }
    }
    return {};
}

}  // namespace vecosim::platform
