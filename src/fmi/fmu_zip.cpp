// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_zip.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <ios>
#include <limits>
#include <map>
#include <system_error>
#include <utility>

#include "miniz.h"

#include "fmi/fmu_paths.h"
#include "fmi/load_error.h"

namespace vecosim::fmi {

namespace {

/// "Version made by" host of ZIP entries written on Unix (APPNOTE 4.4.2.2), whose external attributes carry the mode.
constexpr unsigned kZipHostUnix = 3;
constexpr std::uint32_t kUnixFileTypeMask = 0170000;
constexpr std::uint32_t kUnixSymbolicLink = 0120000;

// Reads the archive from a stream, so that paths are handled by std::filesystem (wide paths on Windows).
std::size_t ReadFromStream(void* opaque, const mz_uint64 offset, void* buffer, const std::size_t count) {
    auto& stream = *static_cast<std::ifstream*>(opaque);
    if (offset > static_cast<mz_uint64>(std::numeric_limits<std::streamoff>::max())) {
        return 0;
    }
    stream.clear();
    stream.seekg(static_cast<std::streamoff>(offset));
    stream.read(static_cast<char*>(buffer), static_cast<std::streamsize>(count));
    return static_cast<std::size_t>(stream.gcount());
}

// Destination of one decompressed file; refuses more data than the entry declares.
struct FileSink {
    std::ofstream* stream = nullptr;
    std::uint64_t written = 0;
    std::uint64_t limit = 0;
};

std::size_t WriteToFile(void* opaque, const mz_uint64 /*offset*/, const void* buffer, const std::size_t count) {
    auto& sink = *static_cast<FileSink*>(opaque);
    if (count > sink.limit - sink.written) {
        return 0;
    }
    sink.stream->write(static_cast<const char*>(buffer), static_cast<std::streamsize>(count));
    if (!*sink.stream) {
        return 0;
    }
    sink.written += count;
    return count;
}

// Destination of one entry decompressed into memory; refuses more data than the entry declares.
struct MemorySink {
    std::string* content = nullptr;
    std::uint64_t limit = 0;
};

std::size_t WriteToMemory(void* opaque, const mz_uint64 /*offset*/, const void* buffer, const std::size_t count) {
    auto& sink = *static_cast<MemorySink*>(opaque);
    if (count > sink.limit - sink.content->size()) {
        return 0;
    }
    sink.content->append(static_cast<const char*>(buffer), count);
    return count;
}

bool IsSymbolicLink(const mz_zip_archive_file_stat& stat) {
    const unsigned host = static_cast<unsigned>(stat.m_version_made_by) >> 8U;
    return host == kZipHostUnix && ((stat.m_external_attr >> 16U) & kUnixFileTypeMask) == kUnixSymbolicLink;
}

// The entry name for messages: control characters replaced and the length limited, as the name is untrusted.
std::string DisplayName(const std::string& name) {
    constexpr std::size_t kMaxLength = 200;
    std::string display = name.substr(0, kMaxLength);
    std::replace_if(display.begin(), display.end(), [](const char character) { return static_cast<unsigned char>(character) < 0x20U || character == 0x7F; }, '?');
    return name.size() > kMaxLength ? display + "..." : display;
}

[[noreturn]] void ThrowManipulated(const std::string& source, std::string message) {
    ThrowLoadError(source, std::move(message), "The archive is damaged or manipulated; only use FMUs from trusted sources.");
}

FmuZipEntry CheckEntry(mz_zip_archive* archive, const mz_uint index, const std::string& source) {
    mz_zip_archive_file_stat stat {};
    if (mz_zip_reader_file_stat(archive, index, &stat) == MZ_FALSE) {
        ThrowLoadError(source, "The FMU's ZIP directory is damaged.", "Export the FMU again.");
    }
    const std::string name = stat.m_filename;
    // miniz truncates longer names, which could make two entries collide.
    if (name.size() + 1 >= MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE) {
        ThrowManipulated(source, "The FMU contains an entry name longer than " + std::to_string(MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE - 2) + " bytes (\"" + DisplayName(name) + "\").");
    }
    const auto relative_path = SafeEntryPath(name);
    if (!relative_path) {
        ThrowManipulated(source, "The FMU contains the entry \"" + DisplayName(name) + "\", which would be written outside of its folder or is no valid file name.");
    }
    if (IsSymbolicLink(stat)) {
        ThrowLoadError(source, "The FMU contains the symbolic link \"" + DisplayName(name) + "\".", "Symbolic links are not allowed in FMUs; export the FMU without them.");
    }
    if (stat.m_is_encrypted != MZ_FALSE) {
        ThrowLoadError(source, "The FMU contains the encrypted entry \"" + DisplayName(name) + "\".", "Export the FMU without encryption.");
    }
    if (stat.m_is_supported == MZ_FALSE) {
        ThrowLoadError(source, "The FMU contains the entry \"" + DisplayName(name) + "\" with an unsupported compression method.",
                       "Export the FMU with Deflate compression or none.");
    }
    return FmuZipEntry {index, *relative_path, stat.m_is_directory != MZ_FALSE, stat.m_uncomp_size};
}

// Key of a path for collision checks; case-insensitive where the file system usually is.
std::string PathKey(const std::filesystem::path& path) {
    std::string key = path.generic_u8string();
#ifdef _WIN32
    std::transform(key.begin(), key.end(), key.begin(), [](const char character) { return static_cast<char>(std::tolower(static_cast<unsigned char>(character))); });
#endif
    return key;
}

// Detects entries that would overwrite each other, and files that are also used as folders.
class CollisionCheck {
   public:
    explicit CollisionCheck(std::string source) : source_(std::move(source)) {}

    void Add(const FmuZipEntry& entry) {
        for (std::filesystem::path parent = entry.relative_path.parent_path(); !parent.empty(); parent = parent.parent_path()) {
            Insert(PathKey(parent), true, entry);
        }
        if (!entry.relative_path.empty()) {
            Insert(PathKey(entry.relative_path), entry.is_directory, entry);
        }
    }

   private:
    void Insert(const std::string& key, const bool is_directory, const FmuZipEntry& entry) {
        const auto [position, inserted] = paths_.try_emplace(key, is_directory);
        if (!inserted && !(position->second && is_directory)) {
            ThrowManipulated(source_, "The FMU contains \"" + DisplayName(entry.relative_path.generic_u8string()) + "\" more than once, or as both a file and a folder.");
        }
    }

    std::string source_;
    std::map<std::string, bool> paths_;  // key -> is a folder
};

}  // namespace

/// The open miniz reader with its stream and the checked directory.
struct FmuZip::Impl {
    std::string source;
    std::ifstream stream;
    mz_zip_archive archive {};
    bool initialized = false;
    std::vector<FmuZipEntry> entries;
    std::uint64_t total_size = 0;

    Impl(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl& operator=(Impl&&) = delete;

    Impl(const std::filesystem::path& fmu, std::string source_name) : source(std::move(source_name)), stream(fmu, std::ios::binary) {}

    ~Impl() {
        if (initialized) {
            mz_zip_reader_end(&archive);
        }
    }

    void Open(const std::filesystem::path& fmu) {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(fmu, error);
        if (!stream || error) {
            ThrowLoadError(source, "The FMU file cannot be opened.", "Check that the file exists and that you may read it.");
        }
        archive.m_pRead = &ReadFromStream;
        archive.m_pIO_opaque = &stream;
        if (mz_zip_reader_init(&archive, size, 0) == MZ_FALSE) {
            ThrowLoadError(source, std::string("The FMU is not a valid ZIP archive (") + mz_zip_get_error_string(mz_zip_get_last_error(&archive)) + ").",
                           "The file is damaged or not an FMU; export the FMU again.");
        }
        initialized = true;
    }

    void CheckEntries(const ExtractionLimits& limits) {
        const mz_uint count = mz_zip_reader_get_num_files(&archive);
        if (count > limits.max_entries) {
            ThrowManipulated(source, "The FMU contains " + std::to_string(count) + " entries, more than the limit of " + std::to_string(limits.max_entries) + ".");
        }
        entries.reserve(count);
        CollisionCheck collisions(source);
        for (mz_uint index = 0; index < count; ++index) {
            FmuZipEntry entry = CheckEntry(&archive, index, source);
            if (entry.size > limits.max_total_size - total_size) {
                ThrowManipulated(source, "The unpacked FMU would be larger than the limit of " + std::to_string(limits.max_total_size) + " bytes.");
            }
            if (entry.relative_path == kModelDescriptionFile && entry.size > limits.max_model_description_size) {
                ThrowManipulated(source, "The model description is larger than the limit of " + std::to_string(limits.max_model_description_size) + " bytes.");
            }
            collisions.Add(entry);
            total_size += entry.size;
            entries.push_back(std::move(entry));
        }
    }

    [[noreturn]] void ThrowNotDecompressed(const FmuZipEntry& entry, const std::string& reason) const {
        ThrowLoadError(source, "The file " + entry.relative_path.generic_u8string() + " of the FMU cannot be unpacked (" + reason + ").",
                       "The FMU may be damaged; export it again. Also check the free disk space.");
    }
};

FmuZip::FmuZip(const std::filesystem::path& fmu, const ExtractionLimits& limits) : impl_(std::make_unique<Impl>(fmu, fmu.u8string())) {
    impl_->Open(fmu);
    impl_->CheckEntries(limits);
}

FmuZip::~FmuZip() = default;

const std::vector<FmuZipEntry>& FmuZip::Entries() const { return impl_->entries; }

std::uint64_t FmuZip::TotalSize() const { return impl_->total_size; }

const std::string& FmuZip::Source() const { return impl_->source; }

const FmuZipEntry* FmuZip::FindModelDescription() const {
    const auto found =
        std::find_if(impl_->entries.begin(), impl_->entries.end(), [](const FmuZipEntry& entry) { return !entry.is_directory && entry.relative_path == kModelDescriptionFile; });
    return found == impl_->entries.end() ? nullptr : &*found;
}

std::string FmuZip::ReadEntry(const FmuZipEntry& entry) {
    if (entry.is_directory) {
        ThrowLoadError(impl_->source, "The FMU entry " + entry.relative_path.generic_u8string() + " is a folder, not a file.", "Export the FMU again.");
    }
    std::string content;
    MemorySink sink {&content, entry.size};
    if (mz_zip_reader_extract_to_callback(&impl_->archive, entry.index, &WriteToMemory, &sink, 0) == MZ_FALSE) {
        impl_->ThrowNotDecompressed(entry, mz_zip_get_error_string(mz_zip_get_last_error(&impl_->archive)));
    }
    if (content.size() != entry.size) {
        impl_->ThrowNotDecompressed(entry, "its size differs from the declared size");
    }
    return content;
}

void FmuZip::ExtractEntry(const FmuZipEntry& entry, const std::filesystem::path& target) {
    std::filesystem::create_directories(target.parent_path());
    std::ofstream stream(target, std::ios::binary | std::ios::trunc);
    if (!stream) {
        ThrowLoadError(impl_->source, "The file " + entry.relative_path.generic_u8string() + " of the FMU cannot be written.",
                       "Check the free disk space and the permissions of the temporary folder.");
    }
    FileSink sink {&stream, 0, entry.size};
    const bool extracted = mz_zip_reader_extract_to_callback(&impl_->archive, entry.index, &WriteToFile, &sink, 0) != MZ_FALSE;
    stream.close();
    if (!extracted || !stream || sink.written != entry.size) {
        impl_->ThrowNotDecompressed(entry, extracted ? "it could not be written completely" : mz_zip_get_error_string(mz_zip_get_last_error(&impl_->archive)));
    }
}

}  // namespace vecosim::fmi
