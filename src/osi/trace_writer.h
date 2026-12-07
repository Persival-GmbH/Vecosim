// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_TRACE_WRITER_H_
#define VECOSIM_OSI_TRACE_WRITER_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include "osi/trace_file_name.h"

namespace vecosim::osi {

/// Size of the length prefix of a frame in a binary trace file.
inline constexpr std::size_t kTraceFrameLengthSize = 4;

/// Largest message a binary trace file can hold: the length prefix has 32 bits.
inline constexpr std::size_t kMaxTraceFrameSize = 0xFFFFFFFFU;

/**
 * @brief Encodes the length prefix of a frame of a binary trace file: 4 bytes, little-endian.
 * @param size Size of the message in bytes.
 * @return The prefix.
 */
std::array<char, kTraceFrameLengthSize> EncodeTraceFrameLength(std::uint32_t size);

/**
 * @brief Writes serialized OSI messages to a binary trace file named by the OSI trace file naming convention.
 *
 * While the recording runs, the frame count in the file name is kIncompleteFrameCount; Close() renames the file to the
 * name with the number of frames. If the process ends without Close() (a crash), the incomplete name stays, and the file
 * is readable by TraceReader up to the last flushed message, because a truncated last frame is ignored. Each
 * message is written as one frame: a length prefix (EncodeTraceFrameLength()) followed by the message bytes. Not
 * thread-safe.
 */
class TraceWriter {
   public:
    /**
     * @brief Creates the folder if needed and the file of the recording.
     *
     * Earlier recordings are kept: their names differ in the timestamp. Only a file with exactly the same name
     * (the incomplete name now, the final name on Close()) is replaced.
     *
     * @param folder Folder of the file.
     * @param parts The fields of the file name; `frames` is ignored.
     * @throws TraceError if the folder or the file cannot be created.
     */
    TraceWriter(const std::filesystem::path& folder, TraceFileNameParts parts);

    /// Closes the file as Close() does; errors are ignored.
    ~TraceWriter();

    TraceWriter(const TraceWriter&) = delete;
    TraceWriter(TraceWriter&&) = delete;
    TraceWriter& operator=(const TraceWriter&) = delete;
    TraceWriter& operator=(TraceWriter&&) = delete;

    /**
     * @brief Appends one message as a frame. The data reaches the file at the latest with the next Flush().
     * @param data The serialized message; may be null only if size is 0.
     * @param size Size of the message in bytes.
     * @throws TraceError if the writer is closed, the message is larger than kMaxTraceFrameSize, or writing fails.
     */
    void Write(const void* data, std::size_t size);

    /**
     * @brief Hands everything written so far to the operating system, so it survives a crash of the process.
     * @throws TraceError if writing fails.
     */
    void Flush();

    /**
     * @brief Flushes and closes the file, and renames it to the name with the frame count. Does nothing if already
     * closed.
     * @return The final path.
     * @throws TraceError if writing or renaming fails; the file is closed, and keeps its incomplete name if the renaming
     *         failed.
     */
    std::filesystem::path Close();

    /// @return The current path of the file: the incomplete name while open, the final name after Close().
    [[nodiscard]] const std::filesystem::path& Path() const { return path_; }

    /// @return Number of frames written.
    [[nodiscard]] std::size_t FrameCount() const { return frames_; }

    /// @return Whether the file is still open for writing.
    [[nodiscard]] bool IsOpen() const { return open_; }

   private:
    TraceFileNameParts parts_;
    std::filesystem::path path_;
    std::ofstream file_;
    std::size_t frames_ = 0;
    bool open_ = false;
};

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_TRACE_WRITER_H_
