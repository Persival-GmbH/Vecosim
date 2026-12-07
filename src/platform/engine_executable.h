// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_ENGINE_EXECUTABLE_H_
#define VECOSIM_PLATFORM_ENGINE_EXECUTABLE_H_

#include <filesystem>
#include <functional>
#include <vector>

namespace vecosim::platform {

/// Reads an environment variable; returns nullptr if it is not set. Replaced in tests.
using EnvironmentLookup = std::function<const char*(const char*)>;

/// Environment variable that names the engine executable explicitly (developers and tests only).
inline constexpr const char* kEngineVariable = "VECOSIM_ENGINE";

/// @return The file name of the engine executable on this platform: `vecosim-cli`, or `vecosim-cli.exe` on Windows.
std::filesystem::path EngineExecutableName();

/**
 * @brief Returns the places where the engine executable `vecosim-cli` may be, in search order, without the
 * environment override:
 *
 * - `<executable>/vecosim-cli`: Linux installs, both executables in one folder (`/usr/bin`), and Windows build folders;
 * - `<executable>/bin/vecosim-cli.exe`: Windows installs (cmake/VecosimInstall.cmake);
 * - the build tree's engine, if known: development builds.
 *
 * The PATH is never searched: an older installed engine must not be used by a newer GUI.
 *
 * @param executable_directory Folder of the running GUI executable.
 * @param build_tree_engine The engine in the build tree; empty for release packages.
 * @return The candidates.
 */
std::vector<std::filesystem::path> EngineExecutableCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_engine);

/**
 * @brief Finds the engine executable.
 *
 * If the environment variable kEngineVariable is set and not empty, it alone decides: its file if it exists, else none,
 * so a mistyped override is noticed instead of silently replaced. Otherwise the first existing regular file of
 * EngineExecutableCandidates() is returned.
 *
 * @param executable_directory Folder of the running GUI executable.
 * @param build_tree_engine The engine in the build tree; empty for release packages.
 * @param lookup Reads environment variables.
 * @return The engine executable, or an empty path if none was found.
 */
std::filesystem::path FindEngineExecutable(const std::filesystem::path& executable_directory, const std::filesystem::path& build_tree_engine, const EnvironmentLookup& lookup);

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_ENGINE_EXECUTABLE_H_
