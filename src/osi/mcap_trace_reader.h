// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_MCAP_TRACE_READER_H_
#define VECOSIM_OSI_MCAP_TRACE_READER_H_

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "osi/mcap_file.h"
#include "osi/message_header.h"
#include "osi/osi_message_type.h"
#include "osi/trace_reader.h"

namespace vecosim::osi {

/// Asked while a trace is indexed; returning true stops indexing early (e.g. when the application closes).
using IndexingCancelled = std::function<bool()>;

/**
 * @brief Random-access reader for one OSI channel of a multi channel trace file (`.mcap`).
 *
 * Opening reads the whole file once: it indexes where every message of the channel is stored and scans its header
 * (version and timestamp), decompressing each chunk once. Reading a frame then decompresses its chunk, which is kept
 * for the next frame, so reading in order decompresses every chunk once more. An incomplete file (a recording that was
 * not closed) is read up to its last complete record. Not thread-safe; use one reader per thread.
 */
class McapTraceReader final : public TraceFrameReader {
   public:
    /**
     * @brief Opens a channel of a trace file and indexes its messages.
     * @param path Path of the trace file.
     * @param channel The topic of the OSI channel; empty: the only OSI channel of the file (SelectOsiChannel()).
     * @param decompressor Decompresses compressed chunks; may be empty for files without compressed chunks.
     * @param cancelled Asked before each message is indexed; if it returns true, indexing stops and the reader has the
     *        messages indexed so far. May be empty.
     * @throws TraceError if the file cannot be read, has no such OSI channel, or a chunk cannot be decompressed.
     */
    McapTraceReader(const std::filesystem::path& path, const std::string& channel, McapDecompressor decompressor, const IndexingCancelled& cancelled = {});

    [[nodiscard]] std::size_t FrameCount() const override { return frames_.size(); }

    [[nodiscard]] OsiMessageType MessageType() const override { return channel_.type; }

    [[nodiscard]] bool HasTruncatedTail() const override { return truncated_tail_; }

    /// @return The channel that is read.
    [[nodiscard]] const McapOsiChannel& Channel() const { return channel_; }

    osi3::SensorData ReadFrame(std::size_t index) override;

    std::string ReadMessage(std::size_t index) override;

    /// Returns the header scanned while indexing; no file access.
    MessageHeader ReadHeader(std::size_t index) override;

   private:
    struct Frame {
        McapMessageLocation location;
        std::optional<MessageHeader> header;  ///< No value if the message's top-level structure is malformed.
    };

    McapFile file_;
    std::filesystem::path path_;
    McapOsiChannel channel_;
    std::vector<Frame> frames_;
    bool truncated_tail_ = false;
};

/**
 * @brief Opens one OSI stream of a trace file for random access.
 * @param path A binary trace (`.osi`) or a multi channel trace (`.mcap`); IsMcapFile() decides, by the extension or the first bytes.
 * @param type Message type of a binary trace; ignored for `.mcap`, whose channel names its type.
 * @param channel The topic of the channel of an `.mcap` file (empty: its only OSI channel); ignored for `.osi`.
 * @param decompressor Decompresses compressed chunks of an `.mcap` file.
 * @param cancelled Stops indexing an `.mcap` file early; may be empty.
 * @return The reader.
 * @throws TraceError if the file cannot be opened or has no such channel.
 */
std::unique_ptr<TraceFrameReader> OpenTraceFrameReader(const std::filesystem::path& path, OsiMessageType type, const std::string& channel, McapDecompressor decompressor,
                                                       const IndexingCancelled& cancelled = {});

/**
 * @param path A file path.
 * @return True if the path has the extension of a multi channel trace file, `.mcap`, in any case.
 */
bool IsMcapPath(const std::filesystem::path& path);

/**
 * @param path A file path.
 * @return True if the file is a multi channel trace: it has the extension `.mcap`, or it begins with the MCAP magic
 *         bytes, so that a file without extension, which the file manager recognizes by its content, opens as well.
 */
bool IsMcapFile(const std::filesystem::path& path);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_MCAP_TRACE_READER_H_
