// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_MCAP_FILE_H_
#define VECOSIM_OSI_MCAP_FILE_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "osi/osi_message_type.h"

namespace vecosim::osi {

/// A schema record of an MCAP file: the type of the messages of the channels that refer to it.
struct McapSchema {
    std::uint16_t id = 0;  ///< Identifier, unique in the file; never 0.
    std::string name;      ///< Type name, e.g. "osi3.SensorView" for an OSI channel.
    std::string encoding;  ///< Schema encoding, "protobuf" for an OSI channel.
};

/// A channel record of an MCAP file: one message stream.
struct McapChannel {
    std::uint16_t id = 0;                         ///< Identifier, unique in the file.
    std::uint16_t schema_id = 0;                  ///< Schema of its messages; 0 for messages without a schema.
    std::string topic;                            ///< Unique name of the channel, e.g. "Esmini.OSMPSensorViewOut".
    std::string message_encoding;                 ///< Encoding of its messages, "protobuf" for an OSI channel.
    std::map<std::string, std::string> metadata;  ///< Key-value pairs, e.g. the OSI version of the channel.
};

/// A message record of an MCAP file.
struct McapMessage {
    std::uint16_t channel_id = 0;    ///< Channel the message belongs to.
    std::uint32_t sequence = 0;      ///< Message counter; 0 if the writer had none.
    std::uint64_t log_time = 0;      ///< Time the message was recorded, in nanoseconds.
    std::uint64_t publish_time = 0;  ///< Time the message was published, in nanoseconds; for OSI its timestamp.
    std::string data;                ///< The message, for OSI a serialized protobuf message.
};

/// An OSI channel of an MCAP file: a channel of serialized top-level OSI messages of a type Vecosim knows.
struct McapOsiChannel {
    std::uint16_t id = 0;                               ///< Channel identifier.
    std::string topic;                                  ///< Channel name.
    OsiMessageType type = OsiMessageType::kSensorView;  ///< Message type, from the schema name.
    std::string osi_version;                            ///< OSI version from the channel metadata, e.g. "3.8.0"; empty if the file names none.
};

/**
 * @brief Decompresses the records of an MCAP chunk.
 *
 * Receives the compression named in the chunk ("zstd" or "lz4"; never empty, uncompressed chunks need no
 * decompression), the compressed records and the size they have uncompressed. Returns the uncompressed records and
 * throws TraceError if they cannot be decompressed. The core library leaves decompression to the caller, because the
 * engine and the GUI link different copies of zstd (see src/compression).
 */
using McapDecompressor = std::function<std::string(const std::string& compression, std::string_view compressed, std::uint64_t uncompressed_size)>;

/**
 * @brief Where a message is stored in an MCAP file, for reading it again with McapFile::ReadMessageAt().
 */
struct McapMessageLocation {
    std::uint64_t record_offset = 0;               ///< File offset of the top-level record that holds the message: the message record or its chunk.
    std::optional<std::uint64_t> offset_in_chunk;  ///< Offset of the message record in the uncompressed records of its chunk; no value outside chunks.
};

/**
 * @param path A file path.
 * @return True if the file begins with the MCAP magic bytes; false if it does not or cannot be read.
 */
bool StartsWithMcapMagic(const std::filesystem::path& path);

/// Metadata key of an OSI channel that holds the OSI version of its messages.
inline constexpr std::string_view kMcapOsiVersionKey = "net.asam.osi.trace.channel.osi_version";

/**
 * @brief Reader for MCAP files (format version 0x30), the format of OSI multi channel trace files (`.mcap`).
 *
 * Opening reads the summary section at the end of the file: the schemas and channels. NextMessage() then reads the
 * messages in file order, both those in chunks and those outside. Compressed chunks are decompressed with the
 * McapDecompressor; without one, reading a compressed chunk throws. CRC checksums are not verified.
 *
 * A file without summary, and an incomplete file (a recording that was not closed, e.g. after a crash: it does not end
 * with the MCAP magic bytes), is read from its data section instead: the schema and channel records before the first
 * message (outside chunks, or else in the first chunk that has any) define the channels, and an incomplete file is read
 * up to its last complete record (IsIncomplete(), HasTruncatedTail()). Not thread-safe; use one reader per thread.
 */
class McapFile {
   public:
    /**
     * @brief Opens an MCAP file and reads its summary.
     * @param path Path of the file.
     * @param decompressor Decompresses compressed chunks; may be empty if only the summary is needed.
     * @throws TraceError if the file cannot be opened, is no MCAP file or is malformed.
     */
    explicit McapFile(const std::filesystem::path& path, McapDecompressor decompressor = {});

    /// @return True if the file does not end with the MCAP magic bytes: a recording that was not closed cleanly.
    [[nodiscard]] bool IsIncomplete() const { return incomplete_; }

    /// @return True once reading an incomplete file has reached a record cut off at its end, which is ignored.
    [[nodiscard]] bool HasTruncatedTail() const { return truncated_tail_; }

    /// @return The profile from the header, e.g. "ros1"; empty for OSI trace files that name none.
    [[nodiscard]] const std::string& Profile() const { return profile_; }

    /// @return The schemas from the summary.
    [[nodiscard]] const std::vector<McapSchema>& Schemas() const { return schemas_; }

    /// @return The channels from the summary, in file order.
    [[nodiscard]] const std::vector<McapChannel>& Channels() const { return channels_; }

    /**
     * @return The channels whose messages are top-level OSI messages of a known type: protobuf messages with a
     * protobuf schema named "osi3.<Type>". Other channels (non-OSI data, unknown OSI types) are left out.
     */
    [[nodiscard]] std::vector<McapOsiChannel> OsiChannels() const;

    /**
     * @brief Reads the next message of the given channels in file order.
     * @param channel_ids Channels whose messages are returned; messages of other channels are skipped.
     * @param location If not null, receives where the message is stored, for ReadMessageAt().
     * @return The message, or no value at the end of the data section (of an incomplete file: at its last complete record).
     * @throws TraceError if the data section is malformed or a chunk cannot be decompressed.
     */
    std::optional<McapMessage> NextMessage(const std::set<std::uint16_t>& channel_ids, McapMessageLocation* location = nullptr);

    /**
     * @brief Reads a message again, in any order; does not change where NextMessage() continues. The chunk read last is
     * kept, so reading the messages of one chunk one after the other decompresses it once.
     * @param location Where the message is stored, as NextMessage() returned it.
     * @return The message.
     * @throws TraceError if there is no message at the location or it cannot be read.
     */
    McapMessage ReadMessageAt(const McapMessageLocation& location);

   private:
    void ReadSummary(std::uint64_t footer_offset);
    void ParseSummary(std::string_view summary);
    // Reads the schema and channel records of the data section, for files without summary.
    void ScanDataSection();
    // Adds a schema or channel record unless one with its id is known; ignores other records.
    void AddDefinition(std::uint8_t opcode, std::string_view content, const std::string& what);
    // The uncompressed records of a chunk record's content.
    std::string ChunkRecords(std::string_view content, const std::string& what) const;
    // Reads the next record of the data section: loads a chunk into chunk_, or returns a message outside a chunk. Sets
    // end at the end of the data section.
    std::optional<McapMessage> NextTopLevelMessage(const std::set<std::uint16_t>& channel_ids, bool& end);
    std::optional<McapMessage> NextChunkMessage(const std::set<std::uint16_t>& channel_ids);
    std::string ReadBytes(std::uint64_t offset, std::uint64_t size);

    std::filesystem::path path_;
    std::ifstream file_;
    McapDecompressor decompressor_;
    std::string profile_;
    std::vector<McapSchema> schemas_;
    std::vector<McapChannel> channels_;
    std::uint64_t data_end_ = 0;                        ///< Offset where the data section ends (where the summary starts).
    std::uint64_t data_start_ = 0;                      ///< Offset of the first record after the header.
    std::uint64_t position_ = 0;                        ///< Offset of the next record of the data section.
    std::string chunk_;                                 ///< Uncompressed records of the current chunk.
    std::uint64_t chunk_offset_ = 0;                    ///< File offset of the current chunk record.
    std::size_t chunk_position_ = 0;                    ///< Offset of the next record in chunk_.
    std::uint64_t last_chunk_record_ = 0;               ///< Offset in chunk_ of the message record returned last.
    std::optional<std::uint64_t> cached_chunk_offset_;  ///< File offset of the chunk in cached_chunk_, for ReadMessageAt().
    std::string cached_chunk_;                          ///< Uncompressed records of the chunk read last by ReadMessageAt().
    bool incomplete_ = false;
    bool truncated_tail_ = false;
};

/**
 * @brief Picks the OSI channel to play from an MCAP file.
 * @param channels The OSI channels of the file (McapFile::OsiChannels()).
 * @param topic The topic to play; empty: the only OSI channel of the file.
 * @return The channel.
 * @throws TraceError if the file has no OSI channel, the topic is not an OSI channel of the file, or no topic is given
 *         and the file has more than one OSI channel. The message lists the OSI channels.
 */
McapOsiChannel SelectOsiChannel(const std::vector<McapOsiChannel>& channels, const std::string& topic);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_MCAP_FILE_H_
