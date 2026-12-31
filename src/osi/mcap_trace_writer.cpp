// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_trace_writer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <set>
#include <utility>

#include "osi_groundtruth.pb.h"
#include "osi_hostvehicledata.pb.h"
#include "osi_motionrequest.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include "osi_sensorviewconfiguration.pb.h"
#include "osi_streamingupdate.pb.h"
#include "osi_trafficcommand.pb.h"
#include "osi_trafficcommandupdate.pb.h"
#include "osi_trafficupdate.pb.h"

#include "osi/mcap_file.h"
#include "osi/message_header.h"
#include "osi/osi_version_check.h"
#include "osi/trace_reader.h"
#include "version.h"

#include <google/protobuf/descriptor.h>
#include <google/protobuf/descriptor.pb.h>

namespace vecosim::osi {

namespace {

constexpr std::string_view kMagic {"\x89MCAP0\r\n", 8};
constexpr std::string_view kProtobuf = "protobuf";
constexpr std::uint16_t kSchemaId = 1;
constexpr std::uint16_t kChannelId = 1;
constexpr std::uint64_t kRecordPrefixSize = 9;  // opcode (1) and content length (8)

enum Opcode : std::uint8_t {
    kHeader = 0x01,
    kFooter = 0x02,
    kSchema = 0x03,
    kChannel = 0x04,
    kMessage = 0x05,
    kChunk = 0x06,
    kMessageIndex = 0x07,
    kChunkIndex = 0x08,
    kStatistics = 0x0B,
    kMetadata = 0x0C,
    kMetadataIndex = 0x0D,
    kSummaryOffset = 0x0E,
    kDataEnd = 0x0F,
};

/// Little-endian encoding of the fields of MCAP records.
class Bytes {
   public:
    template <typename T>
    Bytes& Integer(const T value) {
        constexpr unsigned kBitsPerByte = 8;
        constexpr std::uint64_t kByteMask = 0xFFU;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            bytes_.push_back(static_cast<char>((static_cast<std::uint64_t>(value) >> (kBitsPerByte * i)) & kByteMask));
        }
        return *this;
    }

    Bytes& String(const std::string_view text) {
        Integer(static_cast<std::uint32_t>(text.size()));
        bytes_.append(text);
        return *this;
    }

    Bytes& Raw(const std::string_view bytes) {
        bytes_.append(bytes);
        return *this;
    }

    Bytes& StringMap(const std::map<std::string, std::string>& map) {
        Bytes entries;
        for (const auto& [key, value] : map) {
            entries.String(key).String(value);
        }
        return String(entries.Get());
    }

    Bytes& Record(const std::uint8_t opcode, const std::string_view content) {
        Integer(opcode);
        Integer(static_cast<std::uint64_t>(content.size()));
        bytes_.append(content);
        return *this;
    }

    [[nodiscard]] const std::string& Get() const { return bytes_; }

   private:
    std::string bytes_;
};

std::string Record(const std::uint8_t opcode, const std::string_view content) { return Bytes().Record(opcode, content).Get(); }

const google::protobuf::Descriptor* MessageDescriptor(const OsiMessageType type) {
    switch (type) {
        case OsiMessageType::kGroundTruth:
            return osi3::GroundTruth::descriptor();
        case OsiMessageType::kSensorView:
            return osi3::SensorView::descriptor();
        case OsiMessageType::kSensorData:
            return osi3::SensorData::descriptor();
        case OsiMessageType::kSensorViewConfiguration:
            return osi3::SensorViewConfiguration::descriptor();
        case OsiMessageType::kTrafficCommand:
            return osi3::TrafficCommand::descriptor();
        case OsiMessageType::kTrafficCommandUpdate:
            return osi3::TrafficCommandUpdate::descriptor();
        case OsiMessageType::kTrafficUpdate:
            return osi3::TrafficUpdate::descriptor();
        case OsiMessageType::kMotionRequest:
            return osi3::MotionRequest::descriptor();
        case OsiMessageType::kStreamingUpdate:
            return osi3::StreamingUpdate::descriptor();
        case OsiMessageType::kHostVehicleData:
            return osi3::HostVehicleData::descriptor();
    }
    return osi3::SensorView::descriptor();
}

// Adds a file after the files it imports, each file once.
void AddFile(const google::protobuf::FileDescriptor* file, std::set<std::string>& added, google::protobuf::FileDescriptorSet& set) {
    // Newer protobuf versions return a string view, older ones a string.
    if (!added.insert(std::string(file->name())).second) {
        return;
    }
    for (int index = 0; index < file->dependency_count(); ++index) {
        AddFile(file->dependency(index), added, set);
    }
    file->CopyTo(set.add_file());
}

std::string VersionText(const OsiVersion& version) { return std::to_string(version.major) + "." + std::to_string(version.minor) + "." + std::to_string(version.patch); }

}  // namespace

std::string OsiSchemaData(const OsiMessageType type) {
    google::protobuf::FileDescriptorSet set;
    std::set<std::string> added;
    AddFile(MessageDescriptor(type)->file(), added, set);
    return set.SerializeAsString();
}

std::string IsoDateTime(const std::string_view timestamp) {
    constexpr std::size_t kLength = 16;  // YYYYMMDDTHHMMSSZ
    constexpr std::array<std::size_t, 12> kDigits {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12};
    constexpr std::size_t kSecondsOffset = 13;
    if (timestamp.size() != kLength || timestamp[8] != 'T' || timestamp.back() != 'Z' ||
        !std::all_of(kDigits.begin(), kDigits.end(), [timestamp](const std::size_t index) { return std::isdigit(static_cast<unsigned char>(timestamp[index])) != 0; }) ||
        std::isdigit(static_cast<unsigned char>(timestamp[kSecondsOffset])) == 0 || std::isdigit(static_cast<unsigned char>(timestamp[kSecondsOffset + 1])) == 0) {
        return {};
    }
    const auto part = [timestamp](const std::size_t offset, const std::size_t size) { return std::string(timestamp.substr(offset, size)); };
    return part(0, 4) + "-" + part(4, 2) + "-" + part(6, 2) + "T" + part(9, 2) + ":" + part(11, 2) + ":" + part(kSecondsOffset, 2) + "Z";
}

McapTraceWriter::McapTraceWriter(const std::filesystem::path& folder, TraceFileNameParts parts, std::string topic)
    : parts_(std::move(parts)), topic_(std::move(topic)), schema_data_(OsiSchemaData(parts_.type)) {
    parts_.frames.reset();
    parts_.format = TraceFileFormat::kMcap;
    if (parts_.osi_version.empty()) {
        parts_.osi_version = VersionText(BuiltInOsiVersion());
    }
    path_ = IncompleteTracePath(folder, parts_);
    // Binary mode is required on Windows, where text mode would corrupt the data.
    file_.open(path_, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!file_.is_open()) {
        throw TraceError("Cannot create the trace file " + path_.u8string() + ".");
    }
    open_ = true;
    // Schema, channel and metadata come before the messages, so that a file cut off by a crash still has them.
    Bytes start;
    start.Raw(kMagic).Record(kHeader, Bytes().String("").String(std::string("Vecosim ") + kVersion).Get());
    start.Raw(SchemaRecord()).Raw(ChannelRecord());
    metadata_offset_ = start.Get().size();
    const std::string metadata = MetadataRecord();
    metadata_length_ = metadata.size();
    start.Raw(metadata);
    WriteBytes(start.Get());
    Flush();
}

McapTraceWriter::~McapTraceWriter() {
    try {
        Close();
    } catch (...) {
        // A destructor must not throw; the file keeps its incomplete name and stays readable.
        static_cast<void>(0);
    }
}

std::string McapTraceWriter::SchemaRecord() const {
    return Record(kSchema, Bytes().Integer(kSchemaId).String("osi3." + std::string(ToString(parts_.type))).String(kProtobuf).String(schema_data_).Get());
}

std::string McapTraceWriter::ChannelRecord() const {
    const std::map<std::string, std::string> metadata {{std::string(kMcapOsiVersionKey), parts_.osi_version}, {std::string(kMcapProtobufVersionKey), parts_.protobuf_version}};
    return Record(kChannel, Bytes().Integer(kChannelId).Integer(kSchemaId).String(topic_).String(kProtobuf).StringMap(metadata).Get());
}

std::string McapTraceWriter::MetadataRecord() const {
    std::map<std::string, std::string> metadata {
        {"version", VersionText(BuiltInOsiVersion())},     {"min_osi_version", parts_.osi_version},
        {"max_osi_version", parts_.osi_version},           {"min_protobuf_version", parts_.protobuf_version},
        {"max_protobuf_version", parts_.protobuf_version}, {"description", "Recorded by Vecosim " + std::string(kVersion) + ": " + topic_},
    };
    const std::string creation_time = IsoDateTime(parts_.timestamp);
    if (!creation_time.empty()) {
        metadata["creation_time"] = creation_time;
    }
    return Record(kMetadata, Bytes().String(kMcapOsiTraceMetadataName).StringMap(metadata).Get());
}

void McapTraceWriter::WriteBytes(const std::string& bytes) {
    file_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!file_) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + ".");
    }
    position_ += bytes.size();
}

void McapTraceWriter::Write(const void* data, const std::size_t size) {
    if (!open_) {
        throw TraceError("The trace file " + path_.u8string() + " is closed.");
    }
    if (data == nullptr && size != 0) {
        throw TraceError("A message without data cannot be written to " + path_.u8string() + ".");
    }
    const std::string_view message(static_cast<const char*>(data), size);
    // The publish time is the message's timestamp (OSI multi channel trace file format), the log time the same.
    if (const std::optional<MessageHeader> header = ScanMessageHeader(message.data(), message.size(), parts_.type); header && header->timestamp && *header->timestamp >= 0) {
        last_time_ = static_cast<std::uint64_t>(*header->timestamp);
    }
    const std::string records = Record(kMessage, Bytes().Integer(kChannelId).Integer(std::uint32_t {0}).Integer(last_time_).Integer(last_time_).Raw(message).Get());
    ChunkIndex index;
    index.time = last_time_;
    index.offset = position_;
    index.records_size = records.size();
    const std::string chunk = Record(kChunk, Bytes()
                                                 .Integer(last_time_)
                                                 .Integer(last_time_)
                                                 .Integer(static_cast<std::uint64_t>(records.size()))
                                                 .Integer(std::uint32_t {0})  // no CRC
                                                 .String("")                  // no compression
                                                 .Integer(static_cast<std::uint64_t>(records.size()))
                                                 .Raw(records)
                                                 .Get());
    index.length = chunk.size();
    // The message's record is the first in its chunk: offset 0.
    const std::string message_index =
        Record(kMessageIndex, Bytes().Integer(kChannelId).Integer(static_cast<std::uint32_t>(2 * sizeof(std::uint64_t))).Integer(last_time_).Integer(std::uint64_t {0}).Get());
    index.message_index_offset = position_ + chunk.size();
    index.message_index_length = message_index.size();
    WriteBytes(chunk + message_index);
    chunks_.push_back(index);
    ++frames_;
}

void McapTraceWriter::Flush() {
    if (!open_) {
        return;
    }
    file_.flush();
    if (!file_) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + ".");
    }
}

std::string McapTraceWriter::Summary(const std::uint64_t summary_start) const {
    // The summary groups records of one kind; the summary offset section after it points to each group.
    std::string summary;
    std::string offsets;
    const auto add_group = [&](const std::uint8_t opcode, const std::string& records) {
        offsets += Record(kSummaryOffset, Bytes().Integer(opcode).Integer(summary_start + summary.size()).Integer(static_cast<std::uint64_t>(records.size())).Get());
        summary += records;
    };
    add_group(kSchema, SchemaRecord());
    add_group(kChannel, ChannelRecord());
    // Timestamps need not rise, for example when a source starts over, so the range is taken over all messages.
    const auto [first, last] = std::minmax_element(chunks_.begin(), chunks_.end(), [](const auto& left, const auto& right) { return left.time < right.time; });
    const std::uint64_t start_time = chunks_.empty() ? 0 : first->time;
    const std::uint64_t end_time = chunks_.empty() ? 0 : last->time;
    Bytes message_counts;
    message_counts.Integer(kChannelId).Integer(static_cast<std::uint64_t>(frames_));
    add_group(kStatistics, Record(kStatistics, Bytes()
                                                   .Integer(static_cast<std::uint64_t>(frames_))
                                                   .Integer(std::uint16_t {1})  // schemas
                                                   .Integer(std::uint32_t {1})  // channels
                                                   .Integer(std::uint32_t {0})  // attachments
                                                   .Integer(std::uint32_t {1})  // metadata records
                                                   .Integer(static_cast<std::uint32_t>(chunks_.size()))
                                                   .Integer(start_time)
                                                   .Integer(end_time)
                                                   .String(message_counts.Get())
                                                   .Get()));
    add_group(kMetadataIndex, Record(kMetadataIndex, Bytes().Integer(metadata_offset_).Integer(metadata_length_).String(kMcapOsiTraceMetadataName).Get()));
    std::string chunk_indexes;
    for (const ChunkIndex& chunk : chunks_) {
        Bytes message_index_offsets;
        message_index_offsets.Integer(kChannelId).Integer(chunk.message_index_offset);
        chunk_indexes += Record(kChunkIndex, Bytes()
                                                 .Integer(chunk.time)
                                                 .Integer(chunk.time)
                                                 .Integer(chunk.offset)
                                                 .Integer(chunk.length)
                                                 .String(message_index_offsets.Get())
                                                 .Integer(chunk.message_index_length)
                                                 .String("")
                                                 .Integer(chunk.records_size)
                                                 .Integer(chunk.records_size)
                                                 .Get());
    }
    if (!chunk_indexes.empty()) {
        add_group(kChunkIndex, chunk_indexes);
    }
    const std::uint64_t offsets_start = summary_start + summary.size();
    return summary + offsets + Record(kFooter, Bytes().Integer(summary_start).Integer(offsets_start).Integer(std::uint32_t {0}).Get()) + std::string(kMagic);
}

std::filesystem::path McapTraceWriter::Close() {
    if (!open_) {
        return path_;
    }
    open_ = false;
    bool written = true;
    try {
        const std::string data_end = Record(kDataEnd, Bytes().Integer(std::uint32_t {0}).Get());
        WriteBytes(data_end + Summary(position_ + data_end.size()));
        file_.flush();
        written = static_cast<bool>(file_);
    } catch (const TraceError&) {
        written = false;
    }
    file_.close();
    if (!written || file_.fail()) {
        throw TraceError("Cannot write to the trace file " + path_.u8string() + "; it keeps its incomplete name.");
    }
    path_ = RenameClosedTrace(path_, parts_, frames_);
    return path_;
}

std::unique_ptr<TraceFileWriter> CreateTraceFileWriter(const std::filesystem::path& folder, const TraceFileNameParts& parts, const std::string& topic) {
    if (parts.format == TraceFileFormat::kMcap) {
        return std::make_unique<McapTraceWriter>(folder, parts, topic);
    }
    return std::make_unique<TraceWriter>(folder, parts);
}

}  // namespace vecosim::osi
