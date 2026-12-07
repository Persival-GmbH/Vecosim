// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_ARCHIVE_H_
#define VECOSIM_FMI_FMU_ARCHIVE_H_

#include <filesystem>
#include <string>
#include <string_view>

#include "fmi/fmu_paths.h"
#include "fmi/fmu_zip.h"
#include "fmi/model_description.h"

namespace vecosim::fmi {

/**
 * @brief An FMU unpacked into a folder of its own. Removes the folder on destruction.
 *
 * Each FMU instance is unpacked into its own folder, so that every instance loads its own copy of the shared library
 * (FMUs with global state, such as esmini, support one instance per loaded library).
 */
class FmuArchive {
   public:
    /**
     * @brief Unpacks an FMU.
     *
     * All entries are checked before anything is written: entry names that could escape the target folder (absolute
     * paths, drive letters, `..`; see SafeEntryPath()), entries that collide with each other, symbolic links, encrypted
     * entries, archives beyond the limits and archives larger than the free disk space are rejected. The FMU must contain a `modelDescription.xml`.
     *
     * @param fmu Path of the `.fmu` file.
     * @param target_directory Folder to unpack into; must not exist or be empty. It is created, and removed again if
     * unpacking fails.
     * @param limits Size limits.
     * @return The unpacked FMU, owning the target folder.
     * @throws LoadError with the FMU file as report source if the FMU cannot be unpacked.
     */
    static FmuArchive Extract(const std::filesystem::path& fmu, const std::filesystem::path& target_directory, const ExtractionLimits& limits = ExtractionLimits());

    /// Removes the folder with everything in it; errors are ignored.
    ~FmuArchive();

    FmuArchive(const FmuArchive&) = delete;
    FmuArchive& operator=(const FmuArchive&) = delete;
    /// Moves the ownership of the folder.
    FmuArchive(FmuArchive&& other) noexcept;
    /// Removes the own folder and takes over the other one's.
    FmuArchive& operator=(FmuArchive&& other) noexcept;

    /// @return The `.fmu` file the archive was unpacked from.
    [[nodiscard]] const std::filesystem::path& FmuFile() const { return fmu_; }

    /// @return The folder the FMU was unpacked into (absolute).
    [[nodiscard]] const std::filesystem::path& Root() const { return root_; }

    /// @return Path of the unpacked `modelDescription.xml`.
    [[nodiscard]] std::filesystem::path ModelDescriptionPath() const;

    /// @return Path of the `resources` folder; it may not exist.
    [[nodiscard]] std::filesystem::path ResourcesDirectory() const;

    /// @return The resource location for `fmi2Instantiate`, a `file` URI of ResourcesDirectory().
    [[nodiscard]] std::string ResourcesUri() const;

    /**
     * @brief Returns the path of the shared library for a platform; it is not checked that the file exists.
     * @param model_identifier modelIdentifier of the CoSimulation element.
     * @param platform The platform, by default the current one.
     * @return The absolute path, e.g. `<root>/binaries/linux64/<model_identifier>.so`.
     * @throws LoadError if the model identifier is not safe as a file name (IsSafeModelIdentifier()), e.g. contains a path.
     */
    [[nodiscard]] std::filesystem::path BinaryPath(std::string_view model_identifier, Platform platform = CurrentPlatform()) const;

    /// @return The report source for problems of this FMU: the path of the `.fmu` file.
    [[nodiscard]] std::string Source() const;

   private:
    FmuArchive(std::filesystem::path fmu, std::filesystem::path root);

    std::filesystem::path fmu_;
    std::filesystem::path root_;
};

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_ARCHIVE_H_
