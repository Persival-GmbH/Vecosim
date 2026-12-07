// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_checks.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string_view>
#include <system_error>

#include "fmi/load_error.h"

namespace vecosim::fmi {

namespace {

std::string PlatformDisplayName(const Platform platform) {
    switch (platform) {
        case Platform::kLinux64:
            return "Linux 64-bit";
        case Platform::kWin64:
            return "Windows 64-bit";
    }
    return "this platform";
}

std::optional<report::Report> CheckOsiVersion(const ModelDescription& model_description, const std::vector<OsmpPort>& ports, const std::string& source,
                                              const osi::OsiVersion& built_in) {
    const std::string declared = DeclaredOsiVersion(model_description, ports);
    if (declared.empty()) {
        return std::nullopt;
    }
    const auto version = ParseOsiVersion(declared);
    if (!version) {
        return report::Report {report::Severity::kWarning, source, "The FMU declares the invalid OSI version \"" + declared + "\".",
                               "Set osi-version of the OSMP annotation to the form major.minor.patch, e.g. 3.8.0."};
    }
    osi3::InterfaceVersion interface_version;
    interface_version.set_version_major(version->major);
    interface_version.set_version_minor(version->minor);
    interface_version.set_version_patch(version->patch);
    return osi::CheckInterfaceVersion(interface_version, built_in, source, "The FMU");
}

bool HasDataPort(const std::vector<OsmpPort>& ports) {
    return std::any_of(ports.begin(), ports.end(), [](const OsmpPort& port) { return port.kind == OsmpPortKind::kInput || port.kind == OsmpPortKind::kOutput; });
}

// Platform folders below binaries/ of an unpacked FMU.
std::vector<std::string> AvailablePlatforms(const FmuArchive& archive) {
    std::set<std::string> folders;
    std::error_code error;
    for (std::filesystem::directory_iterator entry(archive.Root() / "binaries", error), end; !error && entry != end; entry.increment(error)) {
        if (entry->is_directory(error)) {
            folders.insert(entry->path().filename().u8string());
        }
    }
    return {folders.begin(), folders.end()};
}

report::Report MissingBinaryReport(const std::string& source, const std::string& model_identifier, const std::vector<std::string>& available_platforms, const Platform platform) {
    std::string available;
    for (const std::string& folder : available_platforms) {
        available += (available.empty() ? "" : ", ") + folder;
    }
    return report::Report {report::Severity::kError, source,
                           "The FMU has no binary for " + PlatformDisplayName(platform) + " (" + BinaryRelativePath(platform, model_identifier).generic_u8string() + ").",
                           available.empty() ? "The FMU contains no binaries; it may be a source-code-only FMU. Use an FMU compiled for " + PlatformDisplayName(platform) + "."
                                             : "The FMU contains binaries for: " + available + ". Use an FMU compiled for " + PlatformDisplayName(platform) + "."};
}

}  // namespace

std::vector<report::Report> CheckOsmpFmu(const ModelDescription& model_description, const std::vector<OsmpPort>& ports, const std::string& source,
                                         const osi::OsiVersion& built_in) {
    std::vector<report::Report> reports;
    if (!model_description.co_simulation) {
        reports.push_back(report::Report {report::Severity::kError, source, "The FMU does not support Co-Simulation.",
                                          "Vecosim runs FMI 2.0 Co-Simulation FMUs; export the model as a Co-Simulation FMU."});
    } else if (model_description.co_simulation->needs_execution_tool) {
        reports.push_back(report::Report {report::Severity::kWarning, source, "The FMU needs an external tool to run.",
                                          "Start the tool the FMU needs before the simulation, or use a standalone FMU."});
    }
    if (!HasDataPort(ports)) {
        reports.push_back(report::Report {report::Severity::kError, source, "The FMU has no OSMP input or output.",
                                          "Vecosim connects FMUs through OSI messages; use an FMU packaged according to OSMP (variables such as "
                                          "OSMPSensorViewIn.base.lo, .base.hi and .size)."});
    }
    if (!model_description.osmp) {
        reports.push_back(report::Report {report::Severity::kInfo, source, "The FMU does not declare the OSMP annotation (net.pmsf.osmp) in its model description.", ""});
    }
    if (auto version_report = CheckOsiVersion(model_description, ports, source, built_in)) {
        reports.push_back(std::move(*version_report));
    }
    std::vector<report::Report> configuration_reports = CheckConfigurationPorts(ports, source);
    reports.insert(reports.end(), configuration_reports.begin(), configuration_reports.end());
    return reports;
}

std::optional<report::Report> CheckBinary(const FmuArchive& archive, const ModelDescription& model_description, const Platform platform) {
    if (!model_description.co_simulation) {
        return std::nullopt;
    }
    std::filesystem::path binary;
    try {
        binary = archive.BinaryPath(model_description.co_simulation->model_identifier, platform);
    } catch (const LoadError& error) {
        return error.Report();
    }
    std::error_code error;
    if (std::filesystem::is_regular_file(binary, error)) {
        return std::nullopt;
    }
    return MissingBinaryReport(archive.Source(), model_description.co_simulation->model_identifier, AvailablePlatforms(archive), platform);
}

std::optional<report::Report> CheckBinaryEntries(const std::vector<std::string>& entries, const ModelDescription& model_description, const std::string& source,
                                                 const Platform platform) {
    if (!model_description.co_simulation) {
        return std::nullopt;
    }
    const std::string& model_identifier = model_description.co_simulation->model_identifier;
    if (!IsSafeModelIdentifier(model_identifier)) {
        return UnsafeModelIdentifierReport(source, model_identifier);
    }
    const std::string binary = BinaryRelativePath(platform, model_identifier).generic_u8string();
    if (std::find(entries.begin(), entries.end(), binary) != entries.end()) {
        return std::nullopt;
    }
    return MissingBinaryReport(source, model_identifier, BinaryPlatformFolders(entries), platform);
}

std::vector<std::string> BinaryPlatformFolders(const std::vector<std::string>& entries) {
    constexpr std::string_view kBinaries = "binaries/";
    std::set<std::string> folders;
    for (const std::string& entry : entries) {
        if (entry.size() <= kBinaries.size() || entry.compare(0, kBinaries.size(), kBinaries) != 0) {
            continue;
        }
        const std::size_t end = entry.find('/', kBinaries.size());
        if (end != std::string::npos && end > kBinaries.size()) {
            folders.insert(entry.substr(kBinaries.size(), end - kBinaries.size()));
        }
    }
    return {folders.begin(), folders.end()};
}

report::Report UnsafeModelIdentifierReport(const std::string& source, const std::string_view model_identifier) {
    return report::Report {report::Severity::kError, source, "The model identifier \"" + std::string(model_identifier) + "\" cannot be used as a file name.",
                           "The FMU does not follow the FMI standard; ask its supplier for a corrected FMU."};
}

std::string DeclaredOsiVersion(const ModelDescription& model_description, const std::vector<OsmpPort>& ports) {
    if (model_description.osmp && !model_description.osmp->osi_version.empty()) {
        return model_description.osmp->osi_version;
    }
    const auto with_version = std::find_if(ports.begin(), ports.end(), [](const OsmpPort& port) { return !port.osi_version.empty(); });
    return with_version == ports.end() ? std::string() : with_version->osi_version;
}

std::optional<osi::OsiVersion> ParseOsiVersion(const std::string& text) {
    std::array<std::uint32_t, 3> parts {};
    const char* position = text.data();
    const char* const end = text.data() + text.size();
    std::size_t count = 0;
    while (count < parts.size()) {
        const auto [last, error] = std::from_chars(position, end, parts.at(count));
        if (error != std::errc() || last == position) {
            return std::nullopt;
        }
        ++count;
        position = last;
        if (position == end) {
            break;
        }
        if (*position != '.') {
            return std::nullopt;
        }
        ++position;
    }
    if (position != end || count < 2) {
        return std::nullopt;
    }
    return osi::OsiVersion {parts.at(0), parts.at(1), parts.at(2)};
}

}  // namespace vecosim::fmi
