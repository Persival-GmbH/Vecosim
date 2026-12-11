// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_reader.h"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <optional>
#include <string>

#include "osi/osi_normalization.h"
#include "report/report.h"

#include <google/protobuf/io/zero_copy_stream.h>

namespace vecosim::osi {

namespace {

constexpr std::uint64_t kLengthPrefixSize = 4;
constexpr int kBitsPerByte = 8;

std::uint32_t DecodeLittleEndian(const std::array<unsigned char, kLengthPrefixSize>& bytes) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        value |= static_cast<std::uint32_t>(bytes.at(i)) << (kBitsPerByte * i);
    }
    return value;
}

/**
 * Streams one frame from the trace file in chunks. Skip() seeks instead of reading, so skipped fields cost no I/O.
 */
class FrameInputStream : public google::protobuf::io::ZeroCopyInputStream {
   public:
    FrameInputStream(std::istream& file, const std::uint64_t offset, const std::uint32_t size) : file_(file), offset_(offset), size_(size) {}

    bool Next(const void** data, int* size) override {
        if (backed_up_ > 0) {
            *data = buffer_.data() + (chunk_size_ - backed_up_);
            *size = static_cast<int>(backed_up_);
            position_ += backed_up_;
            backed_up_ = 0;
            return true;
        }
        if (position_ >= size_ || read_error_) {
            return false;
        }
        chunk_size_ = static_cast<std::size_t>(std::min<std::uint64_t>(buffer_.size(), size_ - position_));
        file_.seekg(static_cast<std::streamoff>(offset_ + position_));
        file_.read(buffer_.data(), static_cast<std::streamsize>(chunk_size_));
        if (!file_) {
            read_error_ = true;
            return false;
        }
        *data = buffer_.data();
        *size = static_cast<int>(chunk_size_);
        position_ += chunk_size_;
        return true;
    }

    void BackUp(const int count) override {
        backed_up_ = static_cast<std::size_t>(count);
        position_ -= backed_up_;
    }

    bool Skip(const int count) override {
        if (count < 0) {
            return false;
        }
        auto remaining = static_cast<std::uint64_t>(count);
        // Backed-up bytes are still in the buffer; only skip past them.
        const std::size_t skipped_in_buffer = std::min<std::size_t>(backed_up_, remaining);
        backed_up_ -= skipped_in_buffer;
        position_ += skipped_in_buffer;
        remaining -= skipped_in_buffer;
        if (remaining == 0) {
            return true;
        }
        // Bytes left in the buffer are behind the new position and must not be returned anymore.
        backed_up_ = 0;
        if (remaining > size_ - position_) {
            position_ = size_;
            return false;
        }
        position_ += remaining;
        return true;
    }

    [[nodiscard]] std::int64_t ByteCount() const override { return static_cast<std::int64_t>(position_); }

    /// @return True if reading from the file failed.
    [[nodiscard]] bool HasReadError() const { return read_error_; }

   private:
    // Large enough for the header fields and many small top-level fields in one read, small enough that skipping a
    // large field wastes little I/O.
    static constexpr std::size_t kChunkSize = std::size_t {16} * 1024;

    std::istream& file_;
    std::uint64_t offset_;
    std::uint64_t size_;
    std::uint64_t position_ = 0;  ///< Bytes consumed so far, relative to the frame start.
    std::array<char, kChunkSize> buffer_ {};
    std::size_t chunk_size_ = 0;  ///< Valid bytes in the buffer.
    std::size_t backed_up_ = 0;   ///< Bytes at the end of the buffer returned by BackUp().
    bool read_error_ = false;
};

}  // namespace

TraceReader::TraceReader(const std::filesystem::path& path, const OsiMessageType type) : path_(path), type_(type) {
    std::error_code error;
    const auto file_size = std::filesystem::file_size(path, error);
    if (error) {
        throw TraceError("Cannot open trace file " + path.string() + ": " + report::ErrorText(error));
    }
    // Binary mode is required on Windows, where text mode would corrupt the protobuf data.
    file_.open(path, std::ios::in | std::ios::binary);
    if (!file_.is_open()) {
        throw TraceError("Cannot open trace file " + path.string());
    }
    IndexFrames(file_size);
}

std::size_t TraceReader::FrameCount() const { return frames_.size(); }

OsiMessageType TraceReader::MessageType() const { return type_; }

bool TraceReader::HasTruncatedTail() const { return truncated_tail_; }

osi3::SensorData TraceReader::ReadFrame(const std::size_t index) {
    const std::string buffer = ReadMessage(index);
    auto sensor_data = ParseNormalized(buffer.data(), buffer.size(), type_);
    if (!sensor_data) {
        throw TraceError("Frame " + std::to_string(index) + " of " + path_.string() + " is not a valid " + std::string(ToString(type_)) + " message");
    }
    return std::move(*sensor_data);
}

std::string TraceReader::ReadMessage(const std::size_t index) {
    const FrameLocation& location = frames_.at(index);
    std::string buffer;
    try {
        buffer.resize(location.size);
    } catch (const std::bad_alloc&) {
        throw TraceError("Frame " + std::to_string(index) + " of " + path_.string() + " is too large (" + std::to_string(location.size) + " bytes)");
    }
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(location.offset));
    file_.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (!file_) {
        throw TraceError("Cannot read frame " + std::to_string(index) + " of " + path_.string());
    }
    return buffer;
}

MessageHeader TraceReader::ReadHeader(const std::size_t index) {
    const FrameLocation& location = frames_.at(index);
    // Protobuf counts stream positions in int; ReadFrame() rejects such frames as well.
    if (location.size > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
        throw TraceError("Frame " + std::to_string(index) + " of " + path_.string() + " is too large (" + std::to_string(location.size) + " bytes)");
    }
    file_.clear();
    FrameInputStream input(file_, location.offset, location.size);
    auto header = ScanMessageHeader(input, type_);
    if (input.HasReadError()) {
        throw TraceError("Cannot read frame " + std::to_string(index) + " of " + path_.string());
    }
    if (!header) {
        throw TraceError("Frame " + std::to_string(index) + " of " + path_.string() + " is not a valid " + std::string(ToString(type_)) + " message");
    }
    return std::move(*header);
}

void TraceReader::IndexFrames(const std::uint64_t file_size) {
    std::uint64_t position = 0;
    std::array<unsigned char, kLengthPrefixSize> prefix {};
    while (position < file_size) {
        if (file_size - position < kLengthPrefixSize) {
            truncated_tail_ = true;
            break;
        }
        file_.seekg(static_cast<std::streamoff>(position));
        file_.read(reinterpret_cast<char*>(prefix.data()), static_cast<std::streamsize>(prefix.size()));
        if (!file_) {
            throw TraceError("Cannot read trace file " + path_.string());
        }
        const std::uint32_t size = DecodeLittleEndian(prefix);
        const std::uint64_t message_offset = position + kLengthPrefixSize;
        if (size > file_size - message_offset) {
            truncated_tail_ = true;
            break;
        }
        frames_.push_back(FrameLocation {message_offset, size});
        position = message_offset + size;
    }
    file_.clear();
}

}  // namespace vecosim::osi
