// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_ZIP_H_
#define VECOSIM_FMI_FMU_ZIP_H_

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "fmi/model_description.h"

namespace vecosim::fmi {

/**
 * @brief Limits that protect against damaged or malicious FMU archives (ZIP bombs).
 */
struct ExtractionLimits {
    std::uint64_t max_entries = 100'000;                                  ///< Maximum number of files and folders.
    std::uint64_t max_total_size = 4ULL * 1024 * 1024 * 1024;             ///< Maximum total uncompressed size in bytes.
    std::uint64_t max_model_description_size = kMaxModelDescriptionSize;  ///< Maximum size of modelDescription.xml in bytes.
};

/// File name of the model description in the FMU root (FMI 2.0 section 2.3).
inline constexpr const char* kModelDescriptionFile = "modelDescription.xml";

/**
 * @brief An entry of an FMU archive whose name and properties have been checked (FmuZip).
 */
struct FmuZipEntry {
    std::uint32_t index = 0;              ///< Index in the ZIP directory.
    std::filesystem::path relative_path;  ///< Safe path relative to the FMU root (SafeEntryPath()); empty for "./".
    bool is_directory = false;            ///< The entry is a folder.
    std::uint64_t size = 0;               ///< Declared uncompressed size in bytes.
};

/**
 * @brief An opened FMU archive whose directory has been checked against the extraction guards, shared by unpacking
 * (FmuArchive) and reading the interface without unpacking (ReadFmuInterface()).
 *
 * Opening rejects, before any entry is decompressed: archives that are no ZIP files, more entries than the limit, entry
 * names that could escape the FMU folder (SafeEntryPath()) or that miniz would truncate, symbolic links, encrypted
 * entries, unsupported compression methods, entries that collide with each other, a total uncompressed size above the
 * limit and a model description above its size limit. Not thread-safe; use one object per thread.
 */
class FmuZip {
   public:
    /**
     * @brief Opens and checks an FMU archive.
     * @param fmu Path of the `.fmu` file.
     * @param limits Size limits.
     * @throws LoadError with the FMU file as report source if the archive cannot be opened or fails a check.
     */
    FmuZip(const std::filesystem::path& fmu, const ExtractionLimits& limits);

    /// Closes the archive.
    ~FmuZip();

    FmuZip(const FmuZip&) = delete;
    FmuZip(FmuZip&&) = delete;
    FmuZip& operator=(const FmuZip&) = delete;
    FmuZip& operator=(FmuZip&&) = delete;

    /// @return All entries in directory order.
    [[nodiscard]] const std::vector<FmuZipEntry>& Entries() const;

    /// @return The sum of the declared uncompressed sizes of all entries.
    [[nodiscard]] std::uint64_t TotalSize() const;

    /// @return The report source for problems of this FMU: the path of the `.fmu` file.
    [[nodiscard]] const std::string& Source() const;

    /**
     * @brief Finds the file entry `modelDescription.xml` in the FMU root.
     * @return The entry, or nullptr if the archive has none.
     */
    [[nodiscard]] const FmuZipEntry* FindModelDescription() const;

    /**
     * @brief Decompresses a file entry into memory; at most its declared size is accepted, and the CRC is checked.
     *
     * The declared size is only bounded by the total size limit, so read small entries only, such as the model
     * description, whose own limit is checked on opening.
     *
     * @param entry A file entry of Entries().
     * @return The content.
     * @throws LoadError if the entry is a folder, cannot be decompressed or differs from its declared size.
     */
    std::string ReadEntry(const FmuZipEntry& entry);

    /**
     * @brief Decompresses a file entry into a file; at most its declared size is written, and the CRC is checked.
     * @param entry An entry of Entries().
     * @param target The file to write; its parent folders are created.
     * @throws LoadError if the file cannot be written or the entry cannot be decompressed.
     */
    void ExtractEntry(const FmuZipEntry& entry, const std::filesystem::path& target);

   private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_ZIP_H_
