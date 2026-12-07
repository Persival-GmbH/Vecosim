// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_EXAMPLE_COPY_H_
#define VECOSIM_EDITOR_EXAMPLE_COPY_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "report/reporter.h"
#include "ssp/ssd_document.h"

/**
 * @file
 * @brief Writable copies of the example systems for Help > Open Example System.
 *
 * The installed examples are read-only, and a run writes its traces next to the system file, so an example is opened
 * as a copy in a temporary folder. The copy keeps pointing at the installed FMUs, scenario and 3D models by absolute
 * path (ssp::SsdDocument::absolute_outside_paths), so it works even if the temporary folder is on another drive. Paths into
 * the example's own folder (its output folder, files next to it) follow the copy and are written relative to it.
 */
namespace vecosim::editor {

/// Folder below the temporary folder that holds the copies of the example systems.
inline constexpr std::string_view kExampleCopyFolder = "vecosim-examples";

/**
 * @brief Returns the folder of the copy of an example system: `<temp>/vecosim-examples/<name>`.
 * @param temp_directory The temporary folder, e.g. QStandardPaths::TempLocation.
 * @param name The example's name (platform::ExampleSystem::name).
 * @return The folder.
 */
std::filesystem::path ExampleCopyDirectory(const std::filesystem::path& temp_directory, std::string_view name);

/**
 * @brief Creates the folder of an example's copy and its parent (`<temp>/vecosim-examples`) for this user only, and
 * checks existing ones: the temporary folder is shared on Linux, so a symbolic link, a folder of another user or one
 * that others can write to is refused (a planted system file could load any FMU when it is run).
 * @param folder The folder of the copy, usually ExampleCopyDirectory().
 * @throws cosim::ConfigurationError for a folder that is refused; std::filesystem::filesystem_error if it cannot be
 * created.
 */
void PrepareExampleCopyDirectory(const std::filesystem::path& folder);

/**
 * @brief Points every path of a system that lies inside one folder into another folder (FMU sources and path
 * parameters, e.g. trace writer output folders); all other paths stay as they are.
 * @param document The system, with absolute paths as read (ssp::ReadSsdDocument()).
 * @param from The folder whose paths move, absolute (generic format).
 * @param to The folder they move to, absolute (generic format).
 * @return The edited system.
 */
ssp::SsdDocument MovePathsInside(const ssp::SsdDocument& document, std::string_view from, std::string_view to);

/**
 * @brief Copies an example system into a folder: the system file, saved with Save As, with absolute paths to
 * the files outside the copy's folder and relative paths inside it, and the files of the example's folder it references (an FMU next to it). Paths into the
 * example's folder (e.g. the trace writers' output folder "output") follow the copy; FMUs, scenarios and models
 * elsewhere (the bundled FMUs, examples/xosc, examples/models) are referenced where they are installed. Existing files of
 * the copy are overwritten, other files in the folder (e.g. traces of earlier runs) are kept.
 * @param example_ssd The example's system file.
 * @param target_directory The folder of the copy, usually ExampleCopyDirectory(); prepared with
 * PrepareExampleCopyDirectory().
 * @param reporter Receives the problems of reading and saving it.
 * @return The copy's system file, `<target_directory>/<file name of example_ssd>`.
 * @throws cosim::ConfigurationError if the example cannot be read or the copy cannot be written;
 * std::filesystem::filesystem_error if a file cannot be copied.
 */
std::filesystem::path CopyExampleSystem(const std::filesystem::path& example_ssd, const std::filesystem::path& target_directory, report::Reporter& reporter);

/**
 * @brief Returns the description of a system (the `description` attribute of its `ssd:System`), e.g. for the tooltip of
 * an example in the Help menu.
 * @param document The system.
 * @return The description; no value if it has none.
 */
std::optional<std::string> SystemDescription(const ssp::SsdDocument& document);

/**
 * @brief Reads the description of a system file (SystemDescription()) for a tooltip. A file that cannot be read has no
 * description here; its problems are reported when it is opened.
 * @param ssd The system file.
 * @return The description; no value if it has none or cannot be read.
 */
std::optional<std::string> ReadSystemDescription(const std::filesystem::path& ssd);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_EXAMPLE_COPY_H_
