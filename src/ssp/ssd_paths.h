// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_PATHS_H_
#define VECOSIM_SSP_SSD_PATHS_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

/**
 * @file
 * @brief Paths in SSD files: FMU sources and path parameters are stored relative to the SSD with forward
 * slashes and are absolute in memory.
 *
 * Pure string logic, independent of the platform Vecosim runs on, so that Windows paths (drive letters, backslashes,
 * UNC shares) are handled and tested the same way on Linux. Paths in memory use the generic format: forward slashes, a
 * root of "/", "C:/" or "//server/share/", no "." components and no ".." after the root.
 */
namespace vecosim::ssp {

/**
 * @brief Returns whether a path as written in an SSD is absolute: "/x", "\\x", "C:/x", "C:\\x", "//server/share" or a
 * `file:` URI.
 * @param path The path.
 * @return True if absolute.
 */
bool IsAbsolutePath(std::string_view path);

/**
 * @brief Normalizes a path lexically: backslashes become slashes, repeated slashes and "." components are removed and
 * ".." components cancel the preceding component. ".." directly below the root is dropped; leading ".." components of a
 * relative path are kept. A `file:` URI is converted to the path it names (percent-decoded).
 * @param path The path.
 * @return The normalized path in the generic format; "." for an empty relative path.
 */
std::string NormalizePath(std::string_view path);

/**
 * @brief Resolves a path as stored in an SSD against the SSD's folder.
 * @param stored The path from the file; relative to the SSD folder, or absolute.
 * @param ssd_directory The absolute folder of the SSD (generic format).
 * @return The normalized absolute path.
 */
std::string ResolvePath(std::string_view stored, std::string_view ssd_directory);

/**
 * @brief Returns a path relative to the SSD folder, as written into an SSD.
 *
 * Drive letters are compared without case; the other components with case.
 *
 * @param path An absolute path; a relative path is returned normalized.
 * @param ssd_directory The absolute folder of the SSD (generic format).
 * @return The relative path with forward slashes, e.g. "fmus/a.fmu" or "../fmus/a.fmu"; "." for the folder itself; no
 *         value if the path has another root (another drive or share), so no relative path exists.
 */
std::optional<std::string> RelativePath(std::string_view path, std::string_view ssd_directory);

/**
 * @brief Returns whether an absolute path lies inside a folder or is the folder itself, compared as RelativePath() does.
 * @param path An absolute path (generic format).
 * @param folder The absolute folder (generic format).
 * @return True if the path has a relative form without "..".
 */
bool IsInsideFolder(std::string_view path, std::string_view folder);

/**
 * @brief Converts a path in the generic format (UTF-8) into a filesystem path.
 * @param path The path.
 * @return The filesystem path.
 */
std::filesystem::path ToFilesystemPath(std::string_view path);

/**
 * @brief Returns the absolute folder of an SSD file in the generic format, for ResolvePath() and RelativePath().
 * @param ssd The SSD file; a relative path is taken relative to the current folder.
 * @return The normalized folder.
 */
std::string SsdDirectory(const std::filesystem::path& ssd);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_PATHS_H_
