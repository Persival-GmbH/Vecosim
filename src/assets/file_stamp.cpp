// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/file_stamp.h"

#include <algorithm>
#include <system_error>

namespace vecosim::assets {

FileStamp ReadFileStamp(const std::filesystem::path& file) {
    FileStamp stamp;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) {
        return stamp;
    }
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    if (error) {
        return stamp;
    }
    const auto modified = std::filesystem::last_write_time(file, error);
    if (error) {
        return stamp;
    }
    stamp.exists = true;
    stamp.size = size;
    stamp.modified = static_cast<std::int64_t>(modified.time_since_epoch().count());
    return stamp;
}

std::vector<StampedFile> StampFiles(const std::vector<std::filesystem::path>& files, const FileStampReader& reader) {
    std::vector<StampedFile> stamped;
    stamped.reserve(files.size());
    for (const auto& file : files) {
        stamped.push_back({file, reader(file)});
    }
    return stamped;
}

bool FilesUnchanged(const std::vector<StampedFile>& files, const FileStampReader& reader) {
    return std::all_of(files.begin(), files.end(), [&reader](const StampedFile& stamped) { return reader(stamped.file) == stamped.stamp; });
}

std::int64_t FileClockNow() { return static_cast<std::int64_t>(std::filesystem::file_time_type::clock::now().time_since_epoch().count()); }

bool ModifiedSince(const std::vector<StampedFile>& files, const std::int64_t time) {
    return std::any_of(files.begin(), files.end(), [time](const StampedFile& stamped) { return stamped.stamp.exists && stamped.stamp.modified >= time; });
}

}  // namespace vecosim::assets
