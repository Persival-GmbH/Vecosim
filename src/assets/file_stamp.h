// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_FILE_STAMP_H_
#define VECOSIM_ASSETS_FILE_STAMP_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

namespace vecosim::assets {

/**
 * @brief What is known about a file without reading it: whether it exists, its size and its modification time.
 *
 * Two equal stamps mean the file is taken as unchanged. A file replaced by one of the same size and modification time
 * is not noticed; that is the price of not reading (or hashing) large models on every session start.
 */
struct FileStamp {
    bool exists = false;        ///< False if the file is missing or not a regular file; size and time are then 0.
    std::uintmax_t size = 0;    ///< Size in bytes.
    std::int64_t modified = 0;  ///< Modification time in ticks of the file clock; only compared, never shown.

    /// @return True if both stamps describe the same file state.
    bool operator==(const FileStamp& other) const { return exists == other.exists && size == other.size && modified == other.modified; }

    /// @return True if the stamps differ.
    bool operator!=(const FileStamp& other) const { return !(*this == other); }
};

/// Reads the stamp of a file; injectable so the cache logic can be tested without touching files.
using FileStampReader = std::function<FileStamp(const std::filesystem::path&)>;

/**
 * @brief Reads the stamp of a file from the file system. Never throws; a file that cannot be read is missing.
 * @param file The file.
 * @return Its stamp.
 */
FileStamp ReadFileStamp(const std::filesystem::path& file);

/**
 * @brief A file together with its stamp at the time it was read.
 */
struct StampedFile {
    std::filesystem::path file;  ///< The file.
    FileStamp stamp;             ///< Its stamp when the model was built from it.
};

/**
 * @brief Stamps files.
 * @param files The files, e.g. every file a model was built from.
 * @param reader Reads the stamps.
 * @return The files with their stamps, in the same order.
 */
std::vector<StampedFile> StampFiles(const std::vector<std::filesystem::path>& files, const FileStampReader& reader);

/**
 * @brief Checks whether stamped files are unchanged, i.e. whether a model built from them is still up to date.
 * @param files The files with their earlier stamps.
 * @param reader Reads the current stamps.
 * @return True if every file still has its stamp.
 */
bool FilesUnchanged(const std::vector<StampedFile>& files, const FileStampReader& reader);

/// @return The current time of the file clock, in the ticks of FileStamp::modified.
std::int64_t FileClockNow();

/**
 * @brief Checks whether one of the files was modified at or after a time, e.g. while a model was read from it.
 * @param files The stamped files; missing files are ignored.
 * @param time A time in the ticks of FileStamp::modified.
 * @return True if a file's modification time is not before the time.
 */
bool ModifiedSince(const std::vector<StampedFile>& files, std::int64_t time);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_FILE_STAMP_H_
