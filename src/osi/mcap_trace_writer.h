// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_MCAP_TRACE_WRITER_H_
#define VECOSIM_OSI_MCAP_TRACE_WRITER_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "osi/osi_message_type.h"
#include "osi/trace_file_name.h"
#include "osi/trace_writer.h"

namespace vecosim::osi {

/// Name of the metadata record that marks an MCAP file as an OSI multi channel trace file.
inline constexpr std::string_view kMcapOsiTraceMetadataName = "net.asam.osi.trace";
/// Metadata key of an OSI channel that holds the protobuf version its messages were created with.
inline constexpr std::string_view kMcapProtobufVersionKey = "net.asam.osi.trace.channel.protobuf_version";

/**
 * @brief The schema of an OSI channel: a serialized `google.protobuf.FileDescriptorSet` of the message's file and all
 * the files it imports, dependencies first, as `protoc --include_imports --descriptor_set_out` writes it. Built from
 * the OSI version Vecosim is built with.
 * @param type The message type.
 * @return The serialized descriptor set.
 */
std::string OsiSchemaData(OsiMessageType type);

/**
 * @brief Converts the timestamp of a trace file name into an ISO 8601 date time.
 * @param timestamp `YYYYMMDDTHHMMSSZ`, e.g. "20261113T101500Z".
 * @return E.g. "2026-11-13T10:15:00Z"; empty if the timestamp has another form.
 */
std::string IsoDateTime(std::string_view timestamp);

/**
 * @brief Writes serialized OSI messages of one stream to a multi channel trace file (`.mcap`) that follows the OSI
 * multi channel trace file format: an indexed MCAP file with one OSI channel, its schema and the OSI trace metadata.
 *
 * The header, the schema, the channel and the metadata record are written first, then every message in a chunk of its
 * own (uncompressed) with its message index. So after a crash, the file is readable up to the last flushed message by
 * readers that read MCAP files without summary, such as McapFile. Close() writes the summary (schema, channel, chunk
 * indexes, metadata index and statistics), the summary offsets, the footer and the closing magic bytes, and renames the
 * file to the name with the number of frames. The publish and log time of a message is its OSI timestamp; a message
 * without timestamp gets the time of the message before it. Not thread-safe.
 */
class McapTraceWriter final : public TraceFileWriter {
   public:
    /**
     * @brief Creates the folder if needed and the file of the recording, and writes its beginning.
     * @param folder Folder of the file.
     * @param parts The fields of the file name; `frames` is ignored, the format is set to kMcap. The type is the
     *        channel's message type; the OSI version (empty: the version Vecosim is built with) and the protobuf version
     *        go into the channel metadata.
     * @param topic Name of the channel, e.g. "Esmini.OSMPSensorViewOut".
     * @throws TraceError if the folder or the file cannot be created or written.
     */
    McapTraceWriter(const std::filesystem::path& folder, TraceFileNameParts parts, std::string topic);

    /// Closes the file as Close() does; errors are ignored.
    ~McapTraceWriter() override;

    McapTraceWriter(const McapTraceWriter&) = delete;
    McapTraceWriter(McapTraceWriter&&) = delete;
    McapTraceWriter& operator=(const McapTraceWriter&) = delete;
    McapTraceWriter& operator=(McapTraceWriter&&) = delete;

    void Write(const void* data, std::size_t size) override;
    void Flush() override;
    std::filesystem::path Close() override;

    [[nodiscard]] const std::filesystem::path& Path() const override { return path_; }

    [[nodiscard]] std::size_t FrameCount() const override { return frames_; }

    [[nodiscard]] bool IsOpen() const override { return open_; }

   private:
    /// What the summary needs to know about a chunk.
    struct ChunkIndex {
        std::uint64_t time = 0;                  ///< Log time of its only message.
        std::uint64_t offset = 0;                ///< File offset of the chunk record.
        std::uint64_t length = 0;                ///< Length of the chunk record, with opcode and length.
        std::uint64_t message_index_offset = 0;  ///< File offset of the message index record after the chunk.
        std::uint64_t message_index_length = 0;  ///< Length of the message index record, with opcode and length.
        std::uint64_t records_size = 0;          ///< Size of the records in the chunk (uncompressed).
    };

    void WriteBytes(const std::string& bytes);
    [[nodiscard]] std::string SchemaRecord() const;
    [[nodiscard]] std::string ChannelRecord() const;
    [[nodiscard]] std::string MetadataRecord() const;
    [[nodiscard]] std::string Summary(std::uint64_t summary_start) const;

    TraceFileNameParts parts_;
    std::string topic_;
    std::string schema_data_;
    std::filesystem::path path_;
    std::ofstream file_;
    std::uint64_t position_ = 0;         ///< Bytes written so far: the file offset of the next record.
    std::uint64_t metadata_offset_ = 0;  ///< File offset of the metadata record.
    std::uint64_t metadata_length_ = 0;  ///< Length of the metadata record, with opcode and length.
    std::vector<ChunkIndex> chunks_;
    std::uint64_t last_time_ = 0;
    std::size_t frames_ = 0;
    bool open_ = false;
};

/**
 * @brief Creates the writer of a recording in the format of the file name parts.
 * @param folder Folder of the file.
 * @param parts The fields of the file name, with the format.
 * @param topic Channel name of an `.mcap` file; unused for `.osi`.
 * @return A TraceWriter or a McapTraceWriter.
 * @throws TraceError if the file cannot be created.
 */
std::unique_ptr<TraceFileWriter> CreateTraceFileWriter(const std::filesystem::path& folder, const TraceFileNameParts& parts, const std::string& topic);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_MCAP_TRACE_WRITER_H_
