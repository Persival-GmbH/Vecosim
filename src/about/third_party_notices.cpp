// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/third_party_notices.h"

#include <filesystem>
#include <sstream>

namespace vecosim::about {

namespace {

constexpr const char* kSeparator = "------------------------------------------------------------------------\n";

void AppendComponent(std::ostringstream& text, const ThirdPartyComponent& component) {
    text << '\n' << kSeparator << component.name << ' ' << component.version << '\n';
    text << "  License: " << component.license << '\n';
    text << "  Purpose: " << component.purpose << '\n';
    if (!component.url.empty()) {
        text << "  Homepage: " << component.url << '\n';
    }
    text << "  License text:";
    for (const auto& file : component.license_files) {
        text << ' ' << file;
    }
    text << '\n';
}

}  // namespace

std::string FormatThirdPartyNotices(const std::vector<ThirdPartyComponent>& components, const std::string_view vecosim_version, const std::string_view qt_version) {
    std::ostringstream text;
    text << "Vecosim " << vecosim_version << ": third-party notices\n\n";
    text << "Vecosim is licensed under the Mozilla Public License 2.0 (" << kVecosimLicenseFile << "). It ships the third-party components\n"
         << "listed below. Their full license texts are in the folder \"" << kLicenseDirectory << "\" next to this file.\n\n";
    text << "Qt " << qt_version << " is used under the GNU Lesser General Public License v3 (LGPL-3.0-only). Its libraries are\n"
         << "linked dynamically and installed as separate files, which can be replaced by a compatible build of Qt.\n";
    const std::string source_url = QtSourceArchiveUrl(qt_version);
    if (!source_url.empty()) {
        text << "The complete source code of Qt " << qt_version << " is available at " << source_url << "\n";
    }
    text << "Third-party code compiled into the Qt libraries (e.g. HarfBuzz, PCRE2, libpng, libjpeg-turbo) is listed with\n"
         << "its licenses and copyright notices in " << kQtThirdPartyNoticesFile << ", taken from Qt's SBOM files in\n"
         << "\"" << kQtSbomDirectory << "\".\n";
    for (const auto& component : components) {
        AppendComponent(text, component);
    }
    return text.str();
}

std::string InstalledSensorModelLicenseFile(const ThirdPartyComponent& model) {
    const std::string name = std::filesystem::u8path(model.source_directory).filename().u8string();
    return std::string(kLicenseDirectory) + "/" + name + "_LICENSE.md";
}

std::string FormatBundledSensorModelNotices(const std::vector<ThirdPartyComponent>& models) {
    if (models.empty()) {
        return {};
    }
    std::ostringstream text;
    text << '\n'
         << kSeparator << "Bundled sensor models\n\n"
         << "The following sensor models are shipped unchanged as FMUs in the folder \"fmus\" of the installation. They are\n"
         << "separate programs under their own licenses, not part of Vecosim; each license is next to its FMU and in the\n"
         << "folder \"" << kLicenseDirectory << "\".\n";
    for (const auto& model : models) {
        text << '\n' << model.name << ' ' << model.version << '\n';
        text << "  License: " << model.license << '\n';
        text << "  Purpose: " << model.purpose << '\n';
        if (!model.url.empty()) {
            text << "  Homepage: " << model.url << '\n';
        }
        text << "  License text: " << InstalledSensorModelLicenseFile(model) << '\n';
    }
    return text.str();
}

}  // namespace vecosim::about
