// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/example_copy.h"

#include <algorithm>
#include <system_error>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "cosim/cosim_error.h"
#include "editor/system_editor.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"

namespace vecosim::editor {

namespace {

// The path moved from one folder into another, if it lies inside the first one.
std::optional<std::string> Moved(const std::string& path, const std::string_view from, const std::string_view to) {
    if (path.empty() || from.empty()) {
        return std::nullopt;
    }
    if (path == from) {
        return std::string(to);
    }
    std::string prefix(from);
    if (prefix.back() != '/') {
        prefix.push_back('/');
    }
    if (path.compare(0, prefix.size(), prefix) != 0) {
        return std::nullopt;
    }
    std::string moved(to);
    if (moved.empty() || moved.back() != '/') {
        moved.push_back('/');
    }
    return moved + path.substr(prefix.size());
}

// Copies a file of the example's folder that the system references to its place in the copy.
void CopyReferencedFile(const std::string& original, const std::string& copy) {
    const std::filesystem::path source = ssp::ToFilesystemPath(original);
    std::error_code error;
    if (!std::filesystem::is_regular_file(source, error)) {
        return;  // A folder (e.g. the output folder) or a missing file: the copy refers to it all the same.
    }
    const std::filesystem::path target = ssp::ToFilesystemPath(copy);
    if (std::filesystem::exists(target, error) && std::filesystem::equivalent(source, target, error)) {
        return;  // copied onto itself
    }
    std::filesystem::create_directories(target.parent_path());
    std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing);
}

// Refuses a folder of the copies that another user could have prepared: a symbolic link, or (POSIX) a folder owned by
// someone else or writable by others. The temporary folder is shared on Linux (/tmp), and a planted system file could
// load any FMU when it is run.
void CheckPrivateDirectory(const std::filesystem::path& folder) {
    const std::string source = folder.u8string();
    const std::string hint = "Remove the folder, or choose another temporary folder (TMPDIR on Linux, TEMP on Windows).";
    std::error_code error;
    if (std::filesystem::is_symlink(folder, error)) {
        cosim::ThrowConfigurationError(source, "The folder of the example copies is a symbolic link, which Vecosim does not follow.", hint);
    }
#ifndef _WIN32
    struct stat status {};

    if (::lstat(folder.c_str(), &status) != 0) {
        cosim::ThrowConfigurationError(source, "The folder of the example copies cannot be checked.", hint);
    }
    if (status.st_uid != ::geteuid() || (status.st_mode & (S_IWGRP | S_IWOTH)) != 0) {  // NOLINT(hicpp-signed-bitwise): POSIX mode bits
        cosim::ThrowConfigurationError(source, "The folder of the example copies belongs to another user or is writable by others.", hint);
    }
#endif
}

}  // namespace

void PrepareExampleCopyDirectory(const std::filesystem::path& folder) {
    // The shared parent <temp>/vecosim-examples and the example's own folder: created for this user only.
    for (const std::filesystem::path& part : {folder.parent_path(), folder}) {
        std::error_code error;
        if (!std::filesystem::exists(std::filesystem::symlink_status(part, error))) {
            std::filesystem::create_directories(part);
            std::filesystem::permissions(part, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace);
        }
        CheckPrivateDirectory(part);
    }
}

std::filesystem::path ExampleCopyDirectory(const std::filesystem::path& temp_directory, const std::string_view name) {
    return temp_directory / std::filesystem::u8path(std::string(kExampleCopyFolder)) / std::filesystem::u8path(std::string(name));
}

ssp::SsdDocument MovePathsInside(const ssp::SsdDocument& document, const std::string_view from, const std::string_view to) {
    ssp::SsdDocument moved = document;
    for (ssp::SsdComponent& component : moved.components) {
        if (component.kind == cosim::NodeKind::kFmu) {
            if (auto source = Moved(component.source, from, to)) {
                component.source = std::move(*source);
            }
        }
        for (ssp::SsdParameter& parameter : component.parameters) {
            if (!parameter.is_path) {
                continue;
            }
            if (auto value = Moved(parameter.value, from, to)) {
                parameter.value = std::move(*value);
            }
        }
    }
    return moved;
}

std::filesystem::path CopyExampleSystem(const std::filesystem::path& example_ssd, const std::filesystem::path& target_directory, report::Reporter& reporter) {
    const std::filesystem::path example = std::filesystem::absolute(example_ssd);
    SystemEditor editor = SystemEditor::Open(example, reporter);
    PrepareExampleCopyDirectory(target_directory);
    const std::filesystem::path copy = std::filesystem::absolute(target_directory) / example.filename();
    const std::string from = ssp::SsdDirectory(example);
    const std::string to = ssp::SsdDirectory(copy);

    // The files of the example's folder that the system references go along with it.
    for (const ssp::SsdComponent& component : editor.Document().components) {
        if (component.kind == cosim::NodeKind::kFmu) {
            if (const auto moved = Moved(component.source, from, to)) {
                CopyReferencedFile(component.source, *moved);
            }
        }
        for (const ssp::SsdParameter& parameter : component.parameters) {
            if (const auto moved = parameter.is_path ? Moved(parameter.value, from, to) : std::nullopt) {
                CopyReferencedFile(parameter.value, *moved);
            }
        }
    }
    editor.Apply([&from, &to](const ssp::SsdDocument& document) { return MovePathsInside(document, from, to); }, "Copy Example");
    // Paths into the copy's folder are written relative to it, the installed FMUs, scenario and models by absolute path, so
    // the copy works wherever the temporary folder is (e.g. on another drive than the installation on Windows) and keeps
    // that style when it is saved again.
    editor.SaveAs(copy, reporter, true);
    return copy;
}

std::optional<std::string> SystemDescription(const ssp::SsdDocument& document) {
    const auto& attributes = document.system_foreign.attributes;
    const auto description = std::find_if(attributes.begin(), attributes.end(), [](const ssp::ForeignAttribute& attribute) { return attribute.name == "description"; });
    if (description == attributes.end() || description->value.empty()) {
        return std::nullopt;
    }
    return description->value;
}

std::optional<std::string> ReadSystemDescription(const std::filesystem::path& ssd) {
    // Without sinks, the problems of reading are not shown: they are reported when the system is opened.
    report::Reporter quiet;
    try {
        return SystemDescription(ssp::ReadSsdDocument(ssd, quiet));
    } catch (const cosim::ReportedError&) {
        return std::nullopt;
    }
}

}  // namespace vecosim::editor
