// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_PATHS_H_
#define VECOSIM_FMI_FMU_PATHS_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace vecosim::fmi {

/// Binary platforms of FMI 2.0 that Vecosim runs on.
enum class Platform : std::uint8_t {
    kLinux64,  ///< binaries/linux64/<modelIdentifier>.so
    kWin64     ///< binaries/win64/<modelIdentifier>.dll
};

/// @return The platform Vecosim was built for.
Platform CurrentPlatform();

/**
 * @brief Returns the FMI 2.0 platform folder name, e.g. "linux64".
 * @param platform The platform.
 * @return The folder name below `binaries/`.
 */
std::string_view PlatformFolder(Platform platform);

/**
 * @brief Checks that a model identifier can safely be used as the file name of the FMU's shared library.
 *
 * FMI 2.0 asks for a C identifier, but FMUs in use also have identifiers such as "osmp-network-proxy". Accepted are
 * letters, digits, `_`, `-` and `.`, except names consisting only of dots and Windows device names; path separators
 * and everything else that could point outside the FMU are rejected.
 *
 * @param model_identifier The modelIdentifier attribute.
 * @return True if it is safe.
 */
bool IsSafeModelIdentifier(std::string_view model_identifier);

/**
 * @brief Returns the path of the FMU's shared library relative to the FMU root, e.g.
 * `binaries/linux64/OSMPDummySensor.so`.
 * @param platform The platform.
 * @param model_identifier The modelIdentifier of the CoSimulation element; must be safe (IsSafeModelIdentifier()).
 * @return The relative path.
 */
std::filesystem::path BinaryRelativePath(Platform platform, std::string_view model_identifier);

/**
 * @brief Converts a ZIP entry name into a path relative to the extraction folder, rejecting every name that could
 * write outside of it (Zip Slip).
 *
 * Rejected are empty names, absolute paths (leading `/` or `\`), drive letters and other colons (also NTFS alternate
 * data streams), `..` components, control characters, backslashes, which ZIP files must not use as separators
 * (APPNOTE 4.4.17), Windows device names, and components ending in a dot or space, which Windows shortens. `.` and
 * empty components are dropped.
 *
 * @param entry_name The entry name as stored in the archive (UTF-8 or CP437).
 * @return The relative path, or no value if the name is unsafe. A name that only consists of `.` components gives an
 * empty path.
 */
std::optional<std::filesystem::path> SafeEntryPath(std::string_view entry_name);

/**
 * @brief Returns the `file` URI of an absolute path, percent-encoded as FMI 2.0 requires for `fmuResourceLocation`,
 * e.g. `file:///tmp/fmu/resources` or `file:///C:/Temp/fmu/resources`.
 * @param absolute_path An absolute path.
 * @return The URI.
 */
std::string FileUri(const std::filesystem::path& absolute_path);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_PATHS_H_
