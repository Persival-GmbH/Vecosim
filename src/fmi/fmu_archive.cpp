// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_archive.h"

#include <cstdint>
#include <system_error>
#include <utility>

#include "fmi/fmu_checks.h"
#include "fmi/fmu_zip.h"
#include "fmi/load_error.h"
#include "report/report.h"

namespace vecosim::fmi {

namespace {

void CheckFreeSpace(const std::filesystem::path& root, const std::uint64_t total_size, const std::string& source) {
    std::error_code error;
    const std::filesystem::space_info space = std::filesystem::space(root, error);
    if (!error && total_size > space.available) {
        ThrowLoadError(source, "The unpacked FMU needs " + std::to_string(total_size) + " bytes, but only " + std::to_string(space.available) + " bytes are free.",
                       "Free disk space in the temporary folder.");
    }
}

void PrepareTargetDirectory(const std::filesystem::path& target_directory, const std::string& source) {
    std::error_code error;
    if (std::filesystem::exists(target_directory, error) && !std::filesystem::is_empty(target_directory, error)) {
        ThrowLoadError(source, "The folder " + target_directory.u8string() + " for unpacking the FMU is not empty.", "Choose an empty or new folder.");
    }
    std::filesystem::create_directories(target_directory, error);
    if (error) {
        ThrowLoadError(source, "The folder " + target_directory.u8string() + " for unpacking the FMU cannot be created (" + report::ErrorText(error) + ").",
                       "Check the permissions of the temporary folder.");
    }
}

void ExtractAll(const std::filesystem::path& fmu, const std::filesystem::path& root, const ExtractionLimits& limits, const std::string& source) {
    FmuZip zip(fmu, limits);
    CheckFreeSpace(root, zip.TotalSize(), source);
    try {
        for (const FmuZipEntry& entry : zip.Entries()) {
            const std::filesystem::path target = root / entry.relative_path;
            if (entry.is_directory) {
                std::filesystem::create_directories(target);
            } else {
                zip.ExtractEntry(entry, target);
            }
        }
    } catch (const std::filesystem::filesystem_error& error) {
        ThrowLoadError(source, std::string("The FMU cannot be unpacked (") + error.what() + ").", "Check the free disk space and the permissions of the temporary folder.");
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(root / kModelDescriptionFile, error)) {
        ThrowLoadError(source, "The FMU contains no modelDescription.xml.", "Every FMU has a modelDescription.xml in its root folder; check that the file is an FMU.");
    }
}

}  // namespace

FmuArchive::FmuArchive(std::filesystem::path fmu, std::filesystem::path root) : fmu_(std::move(fmu)), root_(std::move(root)) {}

FmuArchive FmuArchive::Extract(const std::filesystem::path& fmu, const std::filesystem::path& target_directory, const ExtractionLimits& limits) {
    const std::string source = fmu.u8string();
    std::error_code error;
    std::filesystem::path root = std::filesystem::absolute(target_directory, error);
    if (error || target_directory.empty()) {
        ThrowLoadError(source, "The folder \"" + target_directory.u8string() + "\" for unpacking the FMU is invalid.", "Choose an empty or new folder.");
    }
    PrepareTargetDirectory(root, source);
    // Owns the folder from here on, so that it is removed if unpacking fails.
    FmuArchive archive(fmu, std::move(root));
    ExtractAll(fmu, archive.root_, limits, source);
    return archive;
}

FmuArchive::~FmuArchive() {
    if (!root_.empty()) {
        std::error_code error;
        std::filesystem::remove_all(root_, error);
    }
}

FmuArchive::FmuArchive(FmuArchive&& other) noexcept : fmu_(std::move(other.fmu_)), root_(std::exchange(other.root_, {})) {}

FmuArchive& FmuArchive::operator=(FmuArchive&& other) noexcept {
    if (this != &other) {
        if (!root_.empty()) {
            std::error_code error;
            std::filesystem::remove_all(root_, error);
        }
        fmu_ = std::move(other.fmu_);
        root_ = std::exchange(other.root_, {});
    }
    return *this;
}

std::filesystem::path FmuArchive::ModelDescriptionPath() const { return root_ / kModelDescriptionFile; }

std::filesystem::path FmuArchive::ResourcesDirectory() const { return root_ / "resources"; }

std::string FmuArchive::ResourcesUri() const { return FileUri(ResourcesDirectory()); }

std::filesystem::path FmuArchive::BinaryPath(const std::string_view model_identifier, const Platform platform) const {
    if (!IsSafeModelIdentifier(model_identifier)) {
        throw LoadError(UnsafeModelIdentifierReport(Source(), model_identifier));
    }
    return root_ / BinaryRelativePath(platform, model_identifier);
}

std::string FmuArchive::Source() const { return fmu_.u8string(); }

}  // namespace vecosim::fmi
