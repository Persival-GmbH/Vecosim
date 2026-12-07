// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_OSI_VERSION_CHECK_H_
#define VECOSIM_OSI_OSI_VERSION_CHECK_H_

#include <cstdint>
#include <optional>
#include <string>

#include "osi_version.pb.h"

#include "report/report.h"

namespace vecosim::osi {

/**
 * @brief An OSI interface version.
 */
struct OsiVersion {
    std::uint32_t major = 0;  ///< Major version.
    std::uint32_t minor = 0;  ///< Minor version.
    std::uint32_t patch = 0;  ///< Patch version.
};

/// @return The OSI version Vecosim is built against.
OsiVersion BuiltInOsiVersion();

/**
 * @brief Compares the interface version of a stream with the built-in version.
 *
 * - older minor version: Info
 * - newer minor version: Warning (unknown fields are ignored)
 * - different major version: Error
 * - no version set: Warning
 *
 * @param version Interface version of the stream.
 * @param built_in Version Vecosim is built against.
 * @param source Name of the stream, used as report source.
 * @param subject What the version belongs to, at the start of the message, e.g. "The stream" or "The FMU".
 * @return A report, or no value if the versions match.
 */
std::optional<report::Report> CheckInterfaceVersion(const osi3::InterfaceVersion& version, const OsiVersion& built_in, const std::string& source,
                                                    const std::string& subject = "The stream");

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_OSI_VERSION_CHECK_H_
