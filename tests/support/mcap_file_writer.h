// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_MCAP_FILE_WRITER_H_
#define VECOSIM_TESTS_SUPPORT_MCAP_FILE_WRITER_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vecosim::test {

/// A channel of a test MCAP file; its schema is created from schema_name and schema_encoding.
struct McapTestChannel {
    std::uint16_t id = 1;
    std::string topic;
    std::string schema_name;  ///< e.g. "osi3.SensorView"; empty: a channel without schema.
    std::string schema_encoding = "protobuf";
    std::string message_encoding = "protobuf";
    std::map<std::string, std::string> metadata;
};

/// A message of a test MCAP file.
struct McapTestMessage {
    std::uint16_t channel = 1;
    std::uint64_t publish_time = 0;
    std::string data;
};

/// What a test MCAP file holds. Records of the data section are written in this order: the chunks, then the messages
/// outside chunks.
struct McapTestFile {
    std::string profile;
    std::vector<McapTestChannel> channels;
    std::vector<std::vector<McapTestMessage>> chunks;  ///< Each chunk also holds the schema and channel records.
    std::vector<McapTestMessage> loose_messages;       ///< Messages outside chunks.
    bool with_summary = true;                          ///< Without: the footer's summary start is 0.
    /// The summary repeats the schema and channel records; without, it is empty, which MCAP allows.
    bool summary_with_definitions = true;
    /// A chunk holds only the schema and channel records of the channels first used in it, as the MCAP libraries write
    /// them; otherwise every chunk holds all of them.
    bool definitions_on_first_use = false;
    std::string compression;  ///< Compression named in the chunks, e.g. "zstd".
    /// Compresses the records of a chunk for `compression`; unused if `compression` is empty.
    std::function<std::string(std::string_view)> compress;
};

/// Little-endian encoding of MCAP records, for writing test files.
class McapBytes {
   public:
    template <typename T>
    McapBytes& Integer(const T value) {
        constexpr std::uint64_t kByteMask = 0xFFU;
        constexpr unsigned kBitsPerByte = 8U;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            bytes_.push_back(static_cast<char>((static_cast<std::uint64_t>(value) >> (kBitsPerByte * i)) & kByteMask));
        }
        return *this;
    }

    McapBytes& String(const std::string_view text) {
        Integer(static_cast<std::uint32_t>(text.size()));
        bytes_.append(text);
        return *this;
    }

    McapBytes& Raw(const std::string_view bytes) {
        bytes_.append(bytes);
        return *this;
    }

    McapBytes& Record(const std::uint8_t opcode, const std::string& content) {
        Integer(opcode);
        Integer(static_cast<std::uint64_t>(content.size()));
        bytes_.append(content);
        return *this;
    }

    [[nodiscard]] const std::string& Bytes() const { return bytes_; }

   private:
    std::string bytes_;
};

inline constexpr std::string_view kMcapTestMagic {"\x89MCAP0\r\n", 8};

inline std::string McapSchemaRecord(const std::uint16_t id, const McapTestChannel& channel) {
    McapBytes content;
    content.Integer(id).String(channel.schema_name).String(channel.schema_encoding).Integer(std::uint32_t {0});
    return McapBytes().Record(0x03, content.Bytes()).Bytes();
}

inline std::string McapChannelRecord(const std::uint16_t schema_id, const McapTestChannel& channel) {
    McapBytes metadata;
    for (const auto& [key, value] : channel.metadata) {
        metadata.String(key).String(value);
    }
    McapBytes content;
    content.Integer(channel.id).Integer(schema_id).String(channel.topic).String(channel.message_encoding);
    content.Integer(static_cast<std::uint32_t>(metadata.Bytes().size())).Raw(metadata.Bytes());
    return McapBytes().Record(0x04, content.Bytes()).Bytes();
}

inline std::string McapMessageRecord(const McapTestMessage& message) {
    McapBytes content;
    content.Integer(message.channel).Integer(std::uint32_t {0}).Integer(message.publish_time).Integer(message.publish_time).Raw(message.data);
    return McapBytes().Record(0x05, content.Bytes()).Bytes();
}

/// The schema and channel records of a file; a channel's schema id is its index + 1, 0 without a schema name.
/// With `only`, just the records of the channels in it.
inline std::string McapDefinitionRecords(const McapTestFile& file, const std::set<std::uint16_t>* only = nullptr) {
    std::string records;
    for (std::size_t index = 0; index < file.channels.size(); ++index) {
        const McapTestChannel& channel = file.channels[index];
        if (only != nullptr && only->count(channel.id) == 0) {
            continue;
        }
        const auto schema_id = channel.schema_name.empty() ? std::uint16_t {0} : static_cast<std::uint16_t>(index + 1);
        if (schema_id != 0) {
            records += McapSchemaRecord(schema_id, channel);
        }
        records += McapChannelRecord(schema_id, channel);
    }
    return records;
}

/// The bytes of an MCAP file.
inline std::string McapFileBytes(const McapTestFile& file) {
    McapBytes bytes;
    bytes.Raw(kMcapTestMagic);
    bytes.Record(0x01, McapBytes().String(file.profile).String("vecosim-test").Bytes());
    std::set<std::uint16_t> defined;
    for (const std::vector<McapTestMessage>& chunk : file.chunks) {
        std::set<std::uint16_t> first_used;
        for (const McapTestMessage& message : chunk) {
            if (defined.insert(message.channel).second) {
                first_used.insert(message.channel);
            }
        }
        std::string records = McapDefinitionRecords(file, file.definitions_on_first_use ? &first_used : nullptr);
        for (const McapTestMessage& message : chunk) {
            records += McapMessageRecord(message);
        }
        const std::string stored = file.compression.empty() ? records : file.compress(records);
        McapBytes content;
        content.Integer(std::uint64_t {0}).Integer(std::uint64_t {0}).Integer(static_cast<std::uint64_t>(records.size())).Integer(std::uint32_t {0});
        content.String(file.compression).Integer(static_cast<std::uint64_t>(stored.size())).Raw(stored);
        bytes.Record(0x06, content.Bytes());
    }
    for (const McapTestMessage& message : file.loose_messages) {
        bytes.Raw(McapMessageRecord(message));
    }
    bytes.Record(0x0F, McapBytes().Integer(std::uint32_t {0}).Bytes());
    const std::uint64_t summary_start = file.with_summary ? bytes.Bytes().size() : 0;
    if (file.with_summary && file.summary_with_definitions) {
        bytes.Raw(McapDefinitionRecords(file));
    }
    bytes.Record(0x02, McapBytes().Integer(summary_start).Integer(std::uint64_t {0}).Integer(std::uint32_t {0}).Bytes());
    bytes.Raw(kMcapTestMagic);
    return bytes.Bytes();
}

/// Writes raw bytes to a file.
inline void WriteBytes(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

/// Writes an MCAP file.
inline void WriteMcapFile(const std::filesystem::path& path, const McapTestFile& file) { WriteBytes(path, McapFileBytes(file)); }

/// An OSI channel of a test file with an OSI version in its metadata.
inline McapTestChannel OsiTestChannel(const std::uint16_t id, std::string topic, const std::string& type) {
    McapTestChannel channel;
    channel.id = id;
    channel.topic = std::move(topic);
    channel.schema_name = "osi3." + type;
    channel.metadata["net.asam.osi.trace.channel.osi_version"] = "3.8.0";
    return channel;
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_MCAP_FILE_WRITER_H_
