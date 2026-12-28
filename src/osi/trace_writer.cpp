// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_writer.h"

#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "osi/trace_reader.h"
#include "report/report.h"

namespace vecosim::osi {

namespace {

constexpr unsigned kBitsPerByte = 8;
constexpr unsigned kByteMask = 0xFFU;

}  // namespace

std::array<char, kTraceFrameLengthSize> EncodeTraceFrameLength(const std::uint32_t size) {
    std::array<char, kTraceFrameLengthSize> bytes {};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes.at(i) = static_cast<char>((size >> (kBitsPerByte * i)) & kByteMask);
    }
    return bytes;
}

std::filesystem::path IncompleteTracePath(const std::filesystem::path& folder, const TraceFileNameParts& parts) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) {
        throw TraceError("Cannot create the folder " + folder.u8string() + ": " + report::ErrorText(error));
    }
    TraceFileNameParts incomplete = parts;
    incomplete.frames.reset();
    return folder / std::filesystem::u8path(FormatTraceFileName(incomplete));
}

std::filesystem::path RenameClosedTrace(const std::filesystem::path& path, TraceFileNameParts parts, const std::size_t frames) {
    parts.frames = frames;
    const std::filesystem::path final_path = path.parent_path() / std::filesystem::u8path(FormatTraceFileName(parts));
    std::error_code error;
    std::filesystem::rename(path, final_path, error);
    if (error) {
        throw TraceError("Cannot rename the trace file " + path.u8string() + " to " + final_path.filename().u8string() + ": " + report::ErrorText(error));
    }
    return final_path;
}

TraceWriter::TraceWriter(const std::filesystem::path& folder, TraceFileNameParts parts) : parts_(std::move(parts)) {
    parts_.frames.reset();
    parts_.format = TraceFileFormat::kBinary;
    path_ = IncompleteTracePath(folder, parts_);
    // Binary mode is required on Windows, where text mode would corrupt the protobuf data.
    file_.open(path_, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!file_.is_open()) {
        throw TraceError("Cannot create the trace file " + path_.u8string() + ".");
    }
    open_ = true;
}

TraceWriter::~TraceWriter() {
    try {
        Close();
    } catch (...) {
        // A destructor must not throw; the file keeps its incomplete name and stays readable.
        static_cast<void>(0);
    }
}

void TraceWriter::Write(const void* data, const std::size_t size) {
    if (!open_) {
        throw TraceError("The trace file " + path_.u8string() + " is closed.");
    }
    if (size > kMaxTraceFrameSize) {
        throw TraceError("A message of " + std::to_string(size) + " bytes is too large for the trace file " + path_.u8string() + ".");
    }
    if (data == nullptr && size != 0) {
        throw TraceError("A message without data cannot be written to " + path_.u8string() + ".");
    }
    const auto prefix = EncodeTraceFrameLength(static_cast<std::uint32_t>(size));
    file_.write(prefix.data(), static_cast<std::streamsize>(prefix.size()));
    file_.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!file_) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + ".");
    }
    ++frames_;
}

void TraceWriter::Flush() {
    if (!open_) {
        return;
    }
    file_.flush();
    if (!file_) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + ".");
    }
}

std::filesystem::path TraceWriter::Close() {
    if (!open_) {
        return path_;
    }
    open_ = false;
    file_.flush();
    const bool written = static_cast<bool>(file_);
    file_.close();
    if (!written || file_.fail()) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + "; it keeps its incomplete name.");
    }
    path_ = RenameClosedTrace(path_, parts_, frames_);
    return path_;
}

}  // namespace vecosim::osi
