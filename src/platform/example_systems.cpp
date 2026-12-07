// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/example_systems.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace vecosim::platform {

std::vector<std::filesystem::path> ExampleSystemDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_example_directory) {
    std::vector<std::filesystem::path> candidates {
        executable_directory.parent_path() / "share" / "vecosim" / "examples",
        executable_directory / "examples",
    };
    if (!build_tree_example_directory.empty()) {
        candidates.push_back(build_tree_example_directory);
    }
    return candidates;
}

std::string ExampleSystemTitle(const std::string_view name) {
    std::string title(name);
    std::replace(title.begin(), title.end(), '_', ' ');
    if (!title.empty()) {
        title.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(title.front())));
    }
    return title;
}

std::vector<ExampleSystem> FindExampleSystems(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_example_directory) {
    for (const auto& candidate : ExampleSystemDirectoryCandidates(executable_directory, build_tree_example_directory)) {
        const std::filesystem::path systems = candidate / kExampleSystemsFolder;
        std::error_code error;
        if (!std::filesystem::is_directory(systems, error)) {
            continue;
        }
        std::vector<ExampleSystem> examples;
        for (std::filesystem::directory_iterator entry(systems, error), end; !error && entry != end; entry.increment(error)) {
            const std::string name = entry->path().filename().u8string();
            std::filesystem::path ssd = entry->path() / std::filesystem::u8path(name + ".ssd");
            std::error_code file_error;
            if (std::filesystem::is_regular_file(ssd, file_error)) {
                examples.push_back(ExampleSystem {name, ExampleSystemTitle(name), std::move(ssd)});
            }
        }
        std::sort(examples.begin(), examples.end(), [](const ExampleSystem& lhs, const ExampleSystem& rhs) { return lhs.name < rhs.name; });
        return examples;
    }
    return {};
}

}  // namespace vecosim::platform
