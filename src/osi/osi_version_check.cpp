// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/osi_version_check.h"

namespace vecosim::osi {

namespace {

std::string ToString(const std::uint32_t major, const std::uint32_t minor, const std::uint32_t patch) {
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

std::string ToString(const OsiVersion& version) { return ToString(version.major, version.minor, version.patch); }

}  // namespace

OsiVersion BuiltInOsiVersion() {
    const auto& version = osi3::InterfaceVersion::descriptor()->file()->options().GetExtension(osi3::current_interface_version);
    return OsiVersion {version.version_major(), version.version_minor(), version.version_patch()};
}

std::optional<report::Report> CheckInterfaceVersion(const osi3::InterfaceVersion& version, const OsiVersion& built_in, const std::string& source, const std::string& subject) {
    const std::string stream_version = ToString(version.version_major(), version.version_minor(), version.version_patch());
    const std::string built_in_version = ToString(built_in);

    if (!version.has_version_major() && !version.has_version_minor() && !version.has_version_patch()) {
        return report::Report {report::Severity::kWarning, source, subject + " does not state its OSI version.",
                               "Set the interface_version field in the producer; Vecosim assumes OSI " + built_in_version + "."};
    }
    if (version.version_major() != built_in.major) {
        return report::Report {report::Severity::kError, source, subject + " uses OSI " + stream_version + ", which is not compatible with OSI " + built_in_version + ".",
                               "Use a producer based on OSI 3.x."};
    }
    if (version.version_minor() < built_in.minor) {
        return report::Report {report::Severity::kInfo, source,
                               subject + " uses the older OSI version " + stream_version + "; Vecosim uses OSI " + built_in_version + ". Missing fields are shown as absent.", ""};
    }
    if (version.version_minor() > built_in.minor) {
        return report::Report {
            report::Severity::kWarning, source,
            subject + " uses the newer OSI version " + stream_version + "; Vecosim uses OSI " + built_in_version + ". Unknown fields are ignored.",
            "Update Vecosim to a release based on OSI " + std::to_string(version.version_major()) + "." + std::to_string(version.version_minor()) + " or newer."};
    }
    return std::nullopt;
}

}  // namespace vecosim::osi
