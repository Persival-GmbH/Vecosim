// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ABOUT_THIRD_PARTY_COMPONENTS_H_
#define VECOSIM_ABOUT_THIRD_PARTY_COMPONENTS_H_

#include <string>
#include <string_view>
#include <vector>

namespace vecosim::about {

/// License file of Vecosim itself, relative to the source tree's root.
constexpr const char* kVecosimLicenseFile = "LICENSE";

/**
 * @brief A third-party library or asset shipped with Vecosim.
 *
 * The list is the single source for the About dialog and for the license notices installed with the packages.
 */
struct ThirdPartyComponent {
    std::string name;                        ///< Display name, e.g. "Qt".
    std::string version;                     ///< Version shipped, e.g. "6.12.0".
    std::string license;                     ///< SPDX license expression, e.g. "LGPL-3.0-only".
    std::string purpose;                     ///< What Vecosim uses it for.
    std::string url;                         ///< Project homepage.
    std::vector<std::string> license_files;  ///< Full license texts, relative to the source tree's root (e.g. "licenses/glm.txt").
    /// Folder of the component in the source tree (e.g. "lib/glm"), empty if it is not part of the source tree.
    std::string source_directory;
};

/**
 * @brief Returns all third-party components shipped with Vecosim, libraries first, then assets.
 *
 * Build-only dependencies such as GoogleTest are not listed. Qt and Protocol Buffers are listed with the versions
 * Vecosim was built against.
 *
 * @return The components.
 */
const std::vector<ThirdPartyComponent>& ThirdPartyComponents();

/**
 * @brief Returns the address of the official source archive of a Qt release, e.g.
 * `https://download.qt.io/archive/qt/6.12/6.12.0/single/` for "6.12.0".
 *
 * The archive keeps all releases, unlike `official_releases`, which only holds the current ones.
 *
 * @param qt_version Qt version as "major.minor.patch".
 * @return The address; empty if the version is not of that form.
 */
std::string QtSourceArchiveUrl(std::string_view qt_version);

}  // namespace vecosim::about

#endif  // VECOSIM_ABOUT_THIRD_PARTY_COMPONENTS_H_
