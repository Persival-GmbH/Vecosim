// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_TRACE_READER_H_
#define VECOSIM_OSI_TRACE_READER_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"

#include "osi/message_header.h"
#include "osi/osi_message_type.h"

namespace vecosim::osi {

/**
 * @brief Error while opening or reading a trace file.
 */
class TraceError : public std::runtime_error {
   public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief Random-access reader for binary OSI trace files (`.osi`).
 *
 * A binary trace is a sequence of frames, each a 4-byte little-endian message length followed by the serialized
 * message. On opening, the reader indexes all frame positions, so frames can be read in any order. An incomplete
 * last frame (e.g. from an interrupted recording) is ignored and reported by HasTruncatedTail(). Frames are returned
 * normalized into SensorData. Not thread-safe; use one reader per thread.
 */
class TraceReader {
   public:
    /**
     * @brief Opens a trace file and indexes its frames.
     * @param path Path of the trace file.
     * @param type Message type of the trace (see MessageTypeFromTraceFileName()).
     * @throws TraceError if the file cannot be opened.
     */
    TraceReader(const std::filesystem::path& path, OsiMessageType type);

    /// @return Number of complete frames in the trace.
    [[nodiscard]] std::size_t FrameCount() const;

    /// @return Message type of the trace.
    [[nodiscard]] OsiMessageType MessageType() const;

    /// @return True if the file ends with an incomplete frame, which is ignored.
    [[nodiscard]] bool HasTruncatedTail() const;

    /**
     * @brief Reads and normalizes one frame.
     * @param index Frame index, starting at 0.
     * @return The frame as SensorData.
     * @throws std::out_of_range if the index is not below FrameCount().
     * @throws TraceError if the frame cannot be read or parsed.
     */
    osi3::SensorData ReadFrame(std::size_t index);

    /**
     * @brief Reads one frame as it is stored, without parsing it.
     * @param index Frame index, starting at 0.
     * @return The serialized message.
     * @throws std::out_of_range if the index is not below FrameCount().
     * @throws TraceError if the frame cannot be read.
     */
    std::string ReadMessage(std::size_t index);

    /**
     * @brief Reads only the version and timestamp of one frame, see ScanMessageHeader().
     *
     * Much faster than ReadFrame() for large frames: the frame is not parsed, and its large fields are skipped
     * without reading them from the file.
     *
     * @param index Frame index, starting at 0.
     * @return The header of the frame.
     * @throws std::out_of_range if the index is not below FrameCount().
     * @throws TraceError if the frame cannot be read or its top-level structure is malformed.
     */
    MessageHeader ReadHeader(std::size_t index);

   private:
    struct FrameLocation {
        std::uint64_t offset = 0;  ///< Offset of the message (after the length prefix).
        std::uint32_t size = 0;    ///< Size of the message in bytes.
    };

    void IndexFrames(std::uint64_t file_size);

    std::filesystem::path path_;
    std::ifstream file_;
    OsiMessageType type_;
    std::vector<FrameLocation> frames_;
    bool truncated_tail_ = false;
};

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_TRACE_READER_H_
