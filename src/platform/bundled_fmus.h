// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_BUNDLED_FMUS_H_
#define VECOSIM_PLATFORM_BUNDLED_FMUS_H_

#include <filesystem>
#include <vector>

namespace vecosim::platform {

/**
 * @brief Returns the folders where the FMUs shipped with Vecosim may be, in search order; like the examples
 * (ExampleDirectoryCandidates()).
 *
 * - `<executable>/../share/vecosim/fmus`: installed on Linux
 * - `<executable>/fmus`: installed on Windows (next to the executable)
 * - the build tree's `fmus` folder, where the build stages them (development builds only)
 *
 * @param executable_directory Folder of the running executable.
 * @param build_tree_fmu_directory The build tree's `fmus` folder; empty for release packages.
 * @return The candidate folders.
 */
std::vector<std::filesystem::path> BundledFmuDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_fmu_directory);

/**
 * @brief Finds the FMUs shipped with Vecosim for the library of the orchestration editor: the `.fmu` files
 * (any case of the extension) directly in the first candidate folder that exists.
 * @param executable_directory Folder of the running executable.
 * @param build_tree_fmu_directory The build tree's `fmus` folder; empty for release packages.
 * @return The FMUs, sorted by path; empty if none are installed.
 */
std::vector<std::filesystem::path> FindBundledFmus(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_fmu_directory);

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_BUNDLED_FMUS_H_
