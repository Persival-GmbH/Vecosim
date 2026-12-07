// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_EXAMPLE_TRACE_H_
#define VECOSIM_PLATFORM_EXAMPLE_TRACE_H_

#include <filesystem>
#include <vector>

namespace vecosim::platform {

/// The example trace, relative to the examples folder; its models are in the folder's `models` subfolder.
constexpr const char* kExampleTraceFile = "trace_files/20250501T084511Z_sd_370_2112_84_example.osi";

/**
 * @brief Returns the folders where Vecosim's examples may be, in search order; like the runtime assets
 * (AssetDirectoryCandidates()).
 *
 * - `<executable>/../share/vecosim/examples`: installed on Linux
 * - `<executable>/examples`: installed on Windows (examples next to the executable)
 * - the source tree's `examples` folder, if known: development builds run from the build folder
 *
 * @param executable_directory Folder of the running executable.
 * @param source_example_directory The source tree's `examples` folder; empty for release packages.
 * @return The candidate folders.
 */
std::vector<std::filesystem::path> ExampleDirectoryCandidates(const std::filesystem::path& executable_directory, const std::filesystem::path& source_example_directory);

/**
 * @brief Finds the example trace.
 * @param executable_directory Folder of the running executable.
 * @param source_example_directory The source tree's `examples` folder; empty for release packages.
 * @return kExampleTraceFile in the first candidate of ExampleDirectoryCandidates() that contains it, or an empty path.
 */
std::filesystem::path FindExampleTrace(const std::filesystem::path& executable_directory, const std::filesystem::path& source_example_directory);

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_EXAMPLE_TRACE_H_
