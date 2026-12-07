// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_EXAMPLE_SYSTEMS_H_
#define VECOSIM_PLATFORM_EXAMPLE_SYSTEMS_H_

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vecosim::platform {

/// Folder of the example systems in an examples folder: one subfolder per system, `systems/<name>/<name>.ssd`.
constexpr const char* kExampleSystemsFolder = "systems";

/**
 * @brief An example system shipped with Vecosim, for Help > Open Example System.
 */
struct ExampleSystem {
    std::string name;           ///< Name of its folder and file, e.g. "two_vehicles".
    std::string title;          ///< Menu text made from the name, e.g. "Two vehicles" (ExampleSystemTitle()).
    std::filesystem::path ssd;  ///< The system file, e.g. `<examples>/systems/two_vehicles/two_vehicles.ssd`.
};

/**
 * @brief Returns the examples folders that may hold the example systems, in search order. The example systems reference
 * the bundled FMUs as `../../../fmus`, so they are only complete where `examples` and `fmus` are siblings:
 *
 * - `<executable>/../share/vecosim/examples`: installed on Linux
 * - `<executable>/examples`: installed on Windows (next to the executable)
 * - the build tree's `examples` folder, where the build copies them next to `<build>/fmus` (development builds only)
 *
 * @param executable_directory Folder of the running executable.
 * @param build_tree_example_directory The build tree's `examples` folder; empty for release packages.
 * @return The candidate folders.
 */
std::vector<std::filesystem::path> ExampleSystemDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_example_directory);

/**
 * @brief Makes the menu text of an example system from its name: underscores become spaces, the first letter is upper
 * case ("two_vehicles_with_lidar" -> "Two vehicles with lidar").
 * @param name The name of the example's folder.
 * @return The title.
 */
std::string ExampleSystemTitle(std::string_view name);

/**
 * @brief Finds the example systems: every `systems/<name>/<name>.ssd` in the first candidate folder of
 * ExampleSystemDirectoryCandidates() that has a `systems` folder.
 * @param executable_directory Folder of the running executable.
 * @param build_tree_example_directory The build tree's `examples` folder; empty for release packages.
 * @return The example systems, sorted by name; empty if none are installed.
 */
std::vector<ExampleSystem> FindExampleSystems(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_example_directory);

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_EXAMPLE_SYSTEMS_H_
