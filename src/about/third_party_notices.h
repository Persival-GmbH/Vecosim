// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ABOUT_THIRD_PARTY_NOTICES_H_
#define VECOSIM_ABOUT_THIRD_PARTY_NOTICES_H_

#include <string>
#include <string_view>
#include <vector>

#include "about/third_party_components.h"

namespace vecosim::about {

/// Folder of the installed license texts, relative to the notices file; also the folder in the source tree.
constexpr const char* kLicenseDirectory = "licenses";

/// Notices of the third-party code in the Qt libraries, generated from Qt's SBOM files next to the notices file.
constexpr const char* kQtThirdPartyNoticesFile = "QT-THIRD-PARTY-NOTICES.txt";

/// Folder of the installed SBOM files of the shipped Qt modules, relative to the notices file.
constexpr const char* kQtSbomDirectory = "licenses/qt-sbom";

/**
 * @brief Formats the third-party notices installed with the packages next to the license texts.
 *
 * Lists every component with version, license, purpose, homepage and license files (relative paths as in the source
 * tree, which the packages keep), and states where the source code of the shipped Qt version is available and that
 * the Qt libraries can be replaced.
 *
 * @param components The components, usually ThirdPartyComponents().
 * @param vecosim_version Vecosim's version.
 * @param qt_version The shipped Qt version as "major.minor.patch".
 * @return The text, with LF line endings.
 */
std::string FormatThirdPartyNotices(const std::vector<ThirdPartyComponent>& components, std::string_view vecosim_version, std::string_view qt_version);

/**
 * @brief Returns the installed license file of a bundled sensor model, relative to the notices file: the license staged
 * next to its FMU as `<fmus>/<name>_LICENSE.md` is also installed into kLicenseDirectory under that name.
 * @param model A bundled sensor model (BundledSensorModels()); its source folder's name is the FMU's name.
 * @return E.g. "licenses/lidar_32layer_LICENSE.md".
 */
std::string InstalledSensorModelLicenseFile(const ThirdPartyComponent& model);

/**
 * @brief Formats the section of the third-party notices about the sensor models shipped as FMUs, which
 * are separate programs under their own licenses, appended to FormatThirdPartyNotices() by packages that ship them.
 * @param models The models, usually BundledSensorModels().
 * @return The text, with LF line endings; empty without models.
 */
std::string FormatBundledSensorModelNotices(const std::vector<ThirdPartyComponent>& models);

}  // namespace vecosim::about

#endif  // VECOSIM_ABOUT_THIRD_PARTY_NOTICES_H_
