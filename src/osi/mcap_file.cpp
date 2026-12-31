// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_file.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <new>
#include <system_error>
#include <utility>

#include "osi/trace_reader.h"
#include "report/report.h"

namespace vecosim::osi {

namespace {

// The 8 bytes at the start and at the end of every MCAP file: 0x89, "MCAP", the format version '0' and "\r\n".
constexpr std::array<unsigned char, 8> kMagic {0x89, 'M', 'C', 'A', 'P', '0', '\r', '\n'};
constexpr std::uint64_t kMagicSize = kMagic.size();
// A record starts with its opcode (1 byte) and the length of its content (8 bytes).
constexpr std::uint64_t kRecordPrefixSize = 9;
// The footer: summary start (8), summary offset start (8) and summary CRC (4).
constexpr std::uint64_t kFooterContentSize = 20;
constexpr std::uint64_t kFooterSize = kRecordPrefixSize + kFooterContentSize;
constexpr int kBitsPerByte = 8;

enum Opcode : std::uint8_t {
    kHeader = 0x01,
    kFooter = 0x02,
    kSchema = 0x03,
    kChannel = 0x04,
    kMessage = 0x05,
    kChunk = 0x06,
    kDataEnd = 0x0F,
};

constexpr std::string_view kProtobufEncoding = "protobuf";
constexpr std::string_view kOsiSchemaPrefix = "osi3.";

/// Reads the little-endian fields of a record content; every read checks that the content holds the field.
class FieldReader {
   public:
    FieldReader(const std::string_view content, std::string what) : content_(content), what_(std::move(what)) {}

    template <typename T>
    T Integer() {
        const std::string_view bytes = Take(sizeof(T));
        T value = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            value |= static_cast<T>(static_cast<T>(static_cast<unsigned char>(bytes[i])) << (kBitsPerByte * i));
        }
        return value;
    }

    std::string String() { return std::string(Take(Integer<std::uint32_t>())); }

    std::string_view Bytes32() { return Take(Integer<std::uint32_t>()); }

    std::string_view Bytes64() { return Take(Integer<std::uint64_t>()); }

    std::map<std::string, std::string> Map() {
        FieldReader entries(Take(Integer<std::uint32_t>()), what_);
        std::map<std::string, std::string> map;
        while (!entries.AtEnd()) {
            std::string key = entries.String();
            map[std::move(key)] = entries.String();
        }
        return map;
    }

    std::string_view Rest() { return Take(content_.size() - position_); }

    [[nodiscard]] bool AtEnd() const { return position_ == content_.size(); }

   private:
    std::string_view Take(const std::uint64_t size) {
        if (size > content_.size() - position_) {
            throw TraceError(what_ + " is truncated.");
        }
        const std::string_view bytes = content_.substr(position_, static_cast<std::size_t>(size));
        position_ += static_cast<std::size_t>(size);
        return bytes;
    }

    std::string_view content_;
    std::string what_;
    std::size_t position_ = 0;
};

/// A record inside a buffer: its opcode and content.
struct Record {
    std::uint8_t opcode = 0;
    std::string_view content;
};

// The record at an offset of a buffer; advances the offset behind it.
Record RecordAt(const std::string_view buffer, std::size_t& offset, const std::string& what) {
    FieldReader prefix(buffer.substr(offset), what);
    Record record;
    record.opcode = prefix.Integer<std::uint8_t>();
    record.content = prefix.Bytes64();
    offset += static_cast<std::size_t>(kRecordPrefixSize) + record.content.size();
    return record;
}

McapMessage ParseMessage(const std::string_view content, const std::string& what) {
    FieldReader fields(content, what);
    McapMessage message;
    message.channel_id = fields.Integer<std::uint16_t>();
    message.sequence = fields.Integer<std::uint32_t>();
    message.log_time = fields.Integer<std::uint64_t>();
    message.publish_time = fields.Integer<std::uint64_t>();
    message.data = std::string(fields.Rest());
    return message;
}

// The channel id of a message record, without copying its data.
std::uint16_t MessageChannel(const std::string_view content, const std::string& what) { return FieldReader(content, what).Integer<std::uint16_t>(); }

std::string ChannelList(const std::vector<McapOsiChannel>& channels) {
    std::string list;
    for (const McapOsiChannel& channel : channels) {
        list += (list.empty() ? "" : ", ") + ("\"" + channel.topic + "\" (" + std::string(ToString(channel.type)) + ")");
    }
    return list;
}

}  // namespace

bool StartsWithMcapMagic(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::array<char, kMagicSize> start {};
    if (!file.read(start.data(), static_cast<std::streamsize>(start.size()))) {
        return false;
    }
    return std::equal(start.begin(), start.end(), kMagic.begin(), [](const char read, const unsigned char expected) { return static_cast<unsigned char>(read) == expected; });
}

McapFile::McapFile(const std::filesystem::path& path, McapDecompressor decompressor) : path_(path), decompressor_(std::move(decompressor)) {
    std::error_code error;
    const std::uint64_t file_size = std::filesystem::file_size(path, error);
    if (error) {
        throw TraceError("Cannot open trace file " + path.u8string() + ": " + report::ErrorText(error));
    }
    // Binary mode is required on Windows, where text mode would corrupt the data.
    file_.open(path, std::ios::in | std::ios::binary);
    if (!file_.is_open()) {
        throw TraceError("Cannot open trace file " + path.u8string());
    }
    const std::string magic(kMagic.begin(), kMagic.end());
    if (file_size < kMagicSize + kRecordPrefixSize || ReadBytes(0, kMagicSize) != magic) {
        throw TraceError(path.u8string() + " is no MCAP file (it does not start with the MCAP magic bytes).");
    }
    const std::string what = "The header of " + path.u8string();
    // The header record follows the magic bytes.
    constexpr std::uint64_t kHeaderOffset = kMagicSize;
    const std::string prefix_bytes = ReadBytes(kHeaderOffset, kRecordPrefixSize);
    FieldReader prefix(prefix_bytes, what);
    const auto opcode = prefix.Integer<std::uint8_t>();
    const auto header_size = prefix.Integer<std::uint64_t>();
    const std::uint64_t header_offset = kHeaderOffset + kRecordPrefixSize;
    if (opcode != kHeader || header_size > file_size - header_offset) {
        throw TraceError(path.u8string() + " does not begin with an MCAP header record.");
    }
    profile_ = FieldReader(ReadBytes(header_offset, header_size), what).String();
    data_start_ = header_offset + header_size;
    position_ = data_start_;
    // A file is complete when it ends with the magic bytes, after the footer.
    incomplete_ = file_size < data_start_ + kFooterSize + kMagicSize || ReadBytes(file_size - kMagicSize, kMagicSize) != magic;
    if (incomplete_) {
        data_end_ = file_size;
        ScanDataSection();
        return;
    }
    ReadSummary(file_size - kMagicSize - kFooterSize);
}

std::string McapFile::ReadBytes(const std::uint64_t offset, const std::uint64_t size) {
    std::string bytes;
    try {
        bytes.resize(static_cast<std::size_t>(size));
    } catch (const std::bad_alloc&) {
        throw TraceError("A record of " + path_.u8string() + " is too large (" + std::to_string(size) + " bytes).");
    }
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(bytes.data(), static_cast<std::streamsize>(size));
    if (!file_) {
        throw TraceError("Cannot read " + path_.u8string() + " at offset " + std::to_string(offset) + ".");
    }
    return bytes;
}

void McapFile::ReadSummary(const std::uint64_t footer_offset) {
    const std::string footer = ReadBytes(footer_offset, kFooterSize);
    std::size_t offset = 0;
    const std::string what = "The footer of " + path_.u8string();
    const Record record = RecordAt(footer, offset, what);
    if (record.opcode != kFooter || record.content.size() != kFooterContentSize) {
        throw TraceError(path_.u8string() + " does not end with an MCAP footer record.");
    }
    FieldReader fields(record.content, what);
    const auto summary_start = fields.Integer<std::uint64_t>();
    if (summary_start == 0) {
        // No summary: the schemas and channels are found in the data section.
        data_end_ = footer_offset;
        ScanDataSection();
        return;
    }
    if (summary_start < position_ || summary_start > footer_offset) {
        throw TraceError("The footer of " + path_.u8string() + " points to a summary section outside the file.");
    }
    data_end_ = summary_start;
    ParseSummary(ReadBytes(summary_start, footer_offset - summary_start));
    if (channels_.empty()) {
        // The summary need not repeat the schema and channel records.
        ScanDataSection();
    }
}

void McapFile::ParseSummary(const std::string_view summary) {
    const std::string what = "The summary of " + path_.u8string();
    std::size_t offset = 0;
    while (offset < summary.size()) {
        const Record record = RecordAt(summary, offset, what);
        // Statistics, chunk indexes, metadata indexes and the like are not needed for reading in file order.
        AddDefinition(record.opcode, record.content, what);
    }
}

void McapFile::AddDefinition(const std::uint8_t opcode, const std::string_view content, const std::string& what) {
    FieldReader fields(content, what);
    if (opcode == kSchema) {
        McapSchema schema;
        schema.id = fields.Integer<std::uint16_t>();
        schema.name = fields.String();
        schema.encoding = fields.String();
        if (std::none_of(schemas_.begin(), schemas_.end(), [&schema](const McapSchema& known) { return known.id == schema.id; })) {
            schemas_.push_back(std::move(schema));
        }
    } else if (opcode == kChannel) {
        McapChannel channel;
        channel.id = fields.Integer<std::uint16_t>();
        channel.schema_id = fields.Integer<std::uint16_t>();
        channel.topic = fields.String();
        channel.message_encoding = fields.String();
        channel.metadata = fields.Map();
        if (std::none_of(channels_.begin(), channels_.end(), [&channel](const McapChannel& known) { return known.id == channel.id; })) {
            channels_.push_back(std::move(channel));
        }
    }
}

void McapFile::ScanDataSection() {
    const std::string what = "The data section of " + path_.u8string();
    std::uint64_t offset = data_start_;
    // Only the prefix of message and index records is read. Every chunk is looked into, since writers put the schema
    // and channel records into the chunk where a channel is first used, so a later chunk may bring a new channel.
    while (offset + kRecordPrefixSize <= data_end_) {
        const std::string prefix = ReadBytes(offset, kRecordPrefixSize);
        FieldReader prefix_fields(prefix, what);
        const auto opcode = prefix_fields.Integer<std::uint8_t>();
        const auto size = prefix_fields.Integer<std::uint64_t>();
        const std::uint64_t content_offset = offset + kRecordPrefixSize;
        if (size > data_end_ - content_offset || opcode == kDataEnd) {
            return;  // a record cut off at the end of an incomplete file, or the end of the data section
        }
        if (opcode == kSchema || opcode == kChannel) {
            AddDefinition(opcode, ReadBytes(content_offset, size), what);
        } else if (opcode == kChunk) {
            const std::string records = ChunkRecords(ReadBytes(content_offset, size), what);
            std::size_t position = 0;
            while (position < records.size()) {
                const Record record = RecordAt(records, position, what);
                AddDefinition(record.opcode, record.content, what);
            }
        }
        offset = content_offset + size;
    }
}

std::string McapFile::ChunkRecords(const std::string_view content, const std::string& what) const {
    FieldReader fields(content, what);
    fields.Integer<std::uint64_t>();  // message start time
    fields.Integer<std::uint64_t>();  // message end time
    const auto uncompressed_size = fields.Integer<std::uint64_t>();
    fields.Integer<std::uint32_t>();  // CRC of the uncompressed records, not verified
    const std::string compression = fields.String();
    const std::string_view records = fields.Bytes64();
    if (compression.empty()) {
        return std::string(records);
    }
    if (!decompressor_) {
        throw TraceError("A chunk of " + path_.u8string() + " is compressed with \"" + compression + "\", which cannot be read here.");
    }
    return decompressor_(compression, records, uncompressed_size);
}

std::vector<McapOsiChannel> McapFile::OsiChannels() const {
    std::vector<McapOsiChannel> osi_channels;
    for (const McapChannel& channel : channels_) {
        const auto schema = std::find_if(schemas_.begin(), schemas_.end(), [&channel](const McapSchema& candidate) { return candidate.id == channel.schema_id; });
        if (channel.message_encoding != kProtobufEncoding || schema == schemas_.end() || schema->encoding != kProtobufEncoding ||
            schema->name.compare(0, kOsiSchemaPrefix.size(), kOsiSchemaPrefix) != 0) {
            continue;
        }
        const std::optional<OsiMessageType> type = MessageTypeFromName(std::string_view(schema->name).substr(kOsiSchemaPrefix.size()));
        if (!type) {
            continue;
        }
        McapOsiChannel osi_channel;
        osi_channel.id = channel.id;
        osi_channel.topic = channel.topic;
        osi_channel.type = *type;
        const auto version = channel.metadata.find(std::string(kMcapOsiVersionKey));
        if (version != channel.metadata.end()) {
            osi_channel.osi_version = version->second;
        }
        osi_channels.push_back(std::move(osi_channel));
    }
    return osi_channels;
}

std::optional<McapMessage> McapFile::NextMessage(const std::set<std::uint16_t>& channel_ids, McapMessageLocation* location) {
    while (true) {
        if (std::optional<McapMessage> message = NextChunkMessage(channel_ids)) {
            if (location != nullptr) {
                *location = McapMessageLocation {chunk_offset_, last_chunk_record_};
            }
            return message;
        }
        const std::uint64_t record_offset = position_;
        bool end = false;
        if (std::optional<McapMessage> message = NextTopLevelMessage(channel_ids, end)) {
            if (location != nullptr) {
                *location = McapMessageLocation {record_offset, std::nullopt};
            }
            return message;
        }
        if (end) {
            return std::nullopt;
        }
    }
}

McapMessage McapFile::ReadMessageAt(const McapMessageLocation& location) {
    const std::string what = "A message of " + path_.u8string();
    if (location.record_offset < data_start_ || location.record_offset > data_end_ || data_end_ - location.record_offset < kRecordPrefixSize) {
        throw TraceError(what + " is outside the data section (at offset " + std::to_string(location.record_offset) + ").");
    }
    const std::string prefix = ReadBytes(location.record_offset, kRecordPrefixSize);
    FieldReader prefix_fields(prefix, what);
    const auto opcode = prefix_fields.Integer<std::uint8_t>();
    const auto size = prefix_fields.Integer<std::uint64_t>();
    const std::uint64_t content_offset = location.record_offset + kRecordPrefixSize;
    if (size > data_end_ - content_offset) {
        throw TraceError(what + " reaches beyond the data section (at offset " + std::to_string(location.record_offset) + ").");
    }
    if (!location.offset_in_chunk) {
        if (opcode != kMessage) {
            throw TraceError(what + " is not at offset " + std::to_string(location.record_offset) + ".");
        }
        return ParseMessage(ReadBytes(content_offset, size), what);
    }
    if (opcode != kChunk) {
        throw TraceError(what + " has no chunk at offset " + std::to_string(location.record_offset) + ".");
    }
    if (cached_chunk_offset_ != location.record_offset) {
        cached_chunk_offset_.reset();
        cached_chunk_ = ChunkRecords(ReadBytes(content_offset, size), what);
        cached_chunk_offset_ = location.record_offset;
    }
    if (*location.offset_in_chunk >= cached_chunk_.size()) {
        throw TraceError(what + " is not inside its chunk.");
    }
    auto offset = static_cast<std::size_t>(*location.offset_in_chunk);
    const Record record = RecordAt(cached_chunk_, offset, what);
    if (record.opcode != kMessage) {
        throw TraceError(what + " is not at its place in its chunk.");
    }
    return ParseMessage(record.content, what);
}

std::optional<McapMessage> McapFile::NextChunkMessage(const std::set<std::uint16_t>& channel_ids) {
    const std::string what = "A chunk of " + path_.u8string();
    while (chunk_position_ < chunk_.size()) {
        const std::size_t record_position = chunk_position_;
        const Record record = RecordAt(chunk_, chunk_position_, what);
        if (record.opcode == kMessage && channel_ids.count(MessageChannel(record.content, what)) > 0) {
            last_chunk_record_ = record_position;
            return ParseMessage(record.content, what);
        }
    }
    return std::nullopt;
}

std::optional<McapMessage> McapFile::NextTopLevelMessage(const std::set<std::uint16_t>& channel_ids, bool& end) {
    if (position_ + kRecordPrefixSize > data_end_) {
        truncated_tail_ = incomplete_ && position_ < data_end_;
        end = true;
        return std::nullopt;
    }
    const std::string what = "The data section of " + path_.u8string();
    const std::string prefix = ReadBytes(position_, kRecordPrefixSize);
    FieldReader prefix_fields(prefix, what);
    const auto opcode = prefix_fields.Integer<std::uint8_t>();
    const auto size = prefix_fields.Integer<std::uint64_t>();
    const std::uint64_t content_offset = position_ + kRecordPrefixSize;
    if (size > data_end_ - content_offset) {
        if (incomplete_) {
            // The record being written when the recording ended: everything before it is complete.
            truncated_tail_ = true;
            end = true;
            return std::nullopt;
        }
        throw TraceError(what + " contains a record that reaches beyond it (at offset " + std::to_string(position_) + ").");
    }
    const std::uint64_t record_offset = position_;
    position_ = content_offset + size;
    if (opcode == kDataEnd) {
        end = true;
        return std::nullopt;
    }
    if (opcode == kMessage) {
        const std::string content = ReadBytes(content_offset, size);
        if (channel_ids.count(MessageChannel(content, what)) > 0) {
            return ParseMessage(content, what);
        }
    } else if (opcode == kChunk) {
        chunk_ = ChunkRecords(ReadBytes(content_offset, size), what);
        chunk_offset_ = record_offset;
        chunk_position_ = 0;
    }
    return std::nullopt;
}

McapOsiChannel SelectOsiChannel(const std::vector<McapOsiChannel>& channels, const std::string& topic) {
    if (channels.empty()) {
        throw TraceError("The file has no OSI channel (a channel of protobuf messages with an OSI schema such as osi3.SensorView).");
    }
    if (topic.empty()) {
        if (channels.size() > 1) {
            throw TraceError("The file has " + std::to_string(channels.size()) + " OSI channels: " + ChannelList(channels) + ". Choose the channel to play.");
        }
        return channels.front();
    }
    const auto found = std::find_if(channels.begin(), channels.end(), [&topic](const McapOsiChannel& channel) { return channel.topic == topic; });
    if (found == channels.end()) {
        throw TraceError("The file has no OSI channel \"" + topic + "\"; its OSI channels are " + ChannelList(channels) + ".");
    }
    return *found;
}

}  // namespace vecosim::osi
