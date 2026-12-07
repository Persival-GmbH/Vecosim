// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/example_trace.h"

#include <system_error>

namespace vecosim::platform {

std::vector<std::filesystem::path> ExampleDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& source_example_directory) {
    std::vector<std::filesystem::path> candidates {
        executable_directory.parent_path() / "share" / "vecosim" / "examples",
        executable_directory / "examples",
    };
    if (!source_example_directory.empty()) {
        candidates.push_back(source_example_directory);
    }
    return candidates;
}

std::filesystem::path FindExampleTrace(const std::filesystem::path& executable_directory, const std::filesystem::path& source_example_directory) {
    for (const auto& candidate : ExampleDirectoryCandidates(executable_directory, source_example_directory)) {
        const auto trace = candidate / std::filesystem::u8path(kExampleTraceFile);
        std::error_code error;
        if (std::filesystem::is_regular_file(trace, error)) {
            return trace;
        }
    }
    return {};
}

}  // namespace vecosim::platform
