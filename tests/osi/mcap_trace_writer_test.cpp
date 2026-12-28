// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_trace_writer.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/mcap_file.h"
#include "osi/mcap_trace_reader.h"
#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"
#include "support/temp_directory.h"

#include <google/protobuf/descriptor.h>
#include <google/protobuf/descriptor.pb.h>

namespace vecosim::osi {
namespace {

constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;

std::string SensorViewAt(const std::int64_t seconds, const std::uint64_t host_vehicle = 0) {
    osi3::SensorView view;
    view.mutable_timestamp()->set_seconds(seconds);
    view.mutable_host_vehicle_id()->set_value(host_vehicle);
    return view.SerializeAsString();
}

TraceFileNameParts Parts() { return TraceFileNameParts {"20261113T101500Z", OsiMessageType::kSensorView, "3.7.0", "3.21.12", std::nullopt, "writer", TraceFileFormat::kMcap}; }

std::string ReadBytes(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void WriteBytes(const std::filesystem::path& file, const std::string& bytes) {
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::uint64_t LittleEndian(const std::string& bytes, const std::size_t offset, const std::size_t size) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes.at(offset + i))) << (8 * i);
    }
    return value;
}

// The opcodes of the records between the magic bytes, in file order.
std::vector<int> Opcodes(const std::string& bytes) {
    std::vector<int> opcodes;
    std::size_t offset = 8;
    while (offset + 9 <= bytes.size() - 8) {
        opcodes.push_back(static_cast<unsigned char>(bytes.at(offset)));
        offset += 9 + static_cast<std::size_t>(LittleEndian(bytes, offset + 1, 8));
    }
    return opcodes;
}

// Writes three SensorView messages at 1, 2 and 3 s, without closing the writer.
void WriteThree(McapTraceWriter& writer) {
    for (std::int64_t second = 1; second <= 3; ++second) {
        const std::string message = SensorViewAt(second, static_cast<std::uint64_t>(second));
        writer.Write(message.data(), message.size());
    }
    writer.Flush();
}

TEST(McapTraceWriterTest, WritesAnIncompleteFileAndRenamesItOnClose) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path() / "out", Parts(), "Esmini.OSMPSensorViewOut");
    EXPECT_EQ(writer.Path().filename(), "20261113T101500Z_sv_370_32112_incomplete_writer.mcap");
    EXPECT_TRUE(std::filesystem::exists(writer.Path()));
    WriteThree(writer);
    EXPECT_EQ(writer.FrameCount(), 3U);

    const std::filesystem::path path = writer.Close();

    EXPECT_EQ(path.filename(), "20261113T101500Z_sv_370_32112_3_writer.mcap");
    EXPECT_EQ(writer.Path(), path);
    EXPECT_FALSE(writer.IsOpen());
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(writer.Close(), path);  // closing twice does nothing
}

TEST(McapTraceWriterTest, TheFileHasOneOsiChannelWithTheVersionsOfTheConvention) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "Esmini.OSMPSensorViewOut");
    WriteThree(writer);
    const McapFile mcap(writer.Close());

    EXPECT_FALSE(mcap.IsIncomplete());
    ASSERT_EQ(mcap.Schemas().size(), 1U);
    EXPECT_EQ(mcap.Schemas()[0].name, "osi3.SensorView");
    EXPECT_EQ(mcap.Schemas()[0].encoding, "protobuf");
    const std::vector<McapOsiChannel> channels = mcap.OsiChannels();
    ASSERT_EQ(channels.size(), 1U);
    EXPECT_EQ(channels[0].topic, "Esmini.OSMPSensorViewOut");
    EXPECT_EQ(channels[0].type, OsiMessageType::kSensorView);
    EXPECT_EQ(channels[0].osi_version, "3.7.0");
    EXPECT_EQ(mcap.Channels()[0].metadata.at(std::string(kMcapProtobufVersionKey)), "3.21.12");
}

TEST(McapTraceWriterTest, MessagesArePublishedAtTheirTimestamps) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    WriteThree(writer);
    const std::string no_timestamp = osi3::SensorView().SerializeAsString();
    writer.Write(no_timestamp.data(), no_timestamp.size());
    McapFile mcap(writer.Close());

    std::vector<std::uint64_t> times;
    std::vector<std::uint64_t> host_vehicles;
    while (std::optional<McapMessage> message = mcap.NextMessage({mcap.OsiChannels()[0].id})) {
        EXPECT_EQ(message->log_time, message->publish_time);
        times.push_back(message->publish_time);
        osi3::SensorView view;
        ASSERT_TRUE(view.ParseFromString(message->data));
        host_vehicles.push_back(view.host_vehicle_id().value());
    }
    // A message without timestamp keeps the time of the one before.
    EXPECT_EQ(times, (std::vector<std::uint64_t> {1 * kNanosecondsPerSecond, 2 * kNanosecondsPerSecond, 3 * kNanosecondsPerSecond, 3 * kNanosecondsPerSecond}));
    EXPECT_EQ(host_vehicles, (std::vector<std::uint64_t> {1, 2, 3, 0}));
}

// The message start and end time of the file's statistics record.
std::pair<std::uint64_t, std::uint64_t> StatisticsTimes(const std::string& bytes) {
    constexpr int kStatistics = 0x0B;
    // message count (8), schema count (2), channel count (4), attachment count (4), metadata count (4), chunk count (4)
    constexpr std::size_t kStartTimeOffset = 26;
    std::size_t offset = 8;
    while (offset + 9 <= bytes.size() - 8) {
        const std::size_t content = offset + 9;
        if (static_cast<unsigned char>(bytes.at(offset)) == kStatistics) {
            return {LittleEndian(bytes, content + kStartTimeOffset, 8), LittleEndian(bytes, content + kStartTimeOffset + 8, 8)};
        }
        offset = content + static_cast<std::size_t>(LittleEndian(bytes, offset + 1, 8));
    }
    ADD_FAILURE() << "no statistics record";
    return {};
}

TEST(McapTraceWriterTest, TheStatisticsSpanAllTimestampsWhenTheyDoNotRise) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    for (const std::int64_t second : {5, 2, 9, 1}) {
        const std::string message = SensorViewAt(second);
        writer.Write(message.data(), message.size());
    }

    const auto [start, end] = StatisticsTimes(ReadBytes(writer.Close()));

    EXPECT_EQ(start, 1 * kNanosecondsPerSecond);
    EXPECT_EQ(end, 9 * kNanosecondsPerSecond);
}

TEST(McapTraceWriterTest, TheFileIsAnIndexedMcapFileWithEveryMessageInAChunk) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    WriteThree(writer);
    const std::string bytes = ReadBytes(writer.Close());

    // Data section: header, schema, channel, metadata, (chunk, message index) per message, data end; summary: schema,
    // channel, statistics, metadata index, chunk indexes; summary offsets; footer.
    const std::vector<int> expected {0x01, 0x03, 0x04, 0x0C, 0x06, 0x07, 0x06, 0x07, 0x06, 0x07, 0x0F, 0x03,
                                     0x04, 0x0B, 0x0D, 0x08, 0x08, 0x08, 0x0E, 0x0E, 0x0E, 0x0E, 0x0E, 0x02};
    EXPECT_EQ(Opcodes(bytes), expected);
    EXPECT_EQ(bytes.substr(0, 8), std::string("\x89MCAP0\r\n", 8));
    EXPECT_EQ(bytes.substr(bytes.size() - 8), std::string("\x89MCAP0\r\n", 8));
    // The footer points to the summary, which starts with the schema record, and to the summary offsets.
    const std::size_t footer = bytes.size() - 8 - 29;
    const std::uint64_t summary_start = LittleEndian(bytes, footer + 9, 8);
    EXPECT_EQ(static_cast<unsigned char>(bytes.at(summary_start)), 0x03);
    const std::uint64_t summary_offsets_start = LittleEndian(bytes, footer + 17, 8);
    EXPECT_EQ(static_cast<unsigned char>(bytes.at(summary_offsets_start)), 0x0E);
}

TEST(McapTraceWriterTest, TheFileHasTheOsiTraceMetadata) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    const std::string bytes = ReadBytes(writer.Close());
    for (const std::string text :
         {"net.asam.osi.trace", "min_osi_version", "max_osi_version", "min_protobuf_version", "max_protobuf_version", "creation_time", "2026-11-13T10:15:00Z", "Vecosim"}) {
        EXPECT_NE(bytes.find(text), std::string::npos) << text;
    }
}

TEST(McapTraceWriterTest, AFileOfACrashedRecordingIsReadableUpToItsLastMessage) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    WriteThree(writer);
    // The file as a crash would leave it: flushed, never closed.
    const std::string bytes = ReadBytes(writer.Path());
    const std::filesystem::path crashed = directory.Path() / "crashed.mcap";
    WriteBytes(crashed, bytes);

    McapTraceReader reader(crashed, "", {});
    EXPECT_EQ(reader.FrameCount(), 3U);
    EXPECT_FALSE(reader.HasTruncatedTail());
    EXPECT_EQ(reader.ReadFrame(2).sensor_view(0).host_vehicle_id().value(), 3U);

    // Cut inside the last chunk: the message being written is ignored.
    const std::filesystem::path cut = directory.Path() / "cut.mcap";
    WriteBytes(cut, bytes.substr(0, bytes.size() - 40));
    const McapTraceReader cut_reader(cut, "", {});
    EXPECT_EQ(cut_reader.FrameCount(), 2U);
    EXPECT_TRUE(cut_reader.HasTruncatedTail());
}

TEST(McapTraceWriterTest, WithoutOsiVersionTheBuiltInVersionIsUsed) {
    const test::TempDirectory directory;
    TraceFileNameParts parts = Parts();
    parts.osi_version.clear();
    McapTraceWriter writer(directory.Path(), parts, "sv");
    const McapFile mcap(writer.Close());
    ASSERT_EQ(mcap.OsiChannels().size(), 1U);
    EXPECT_FALSE(mcap.OsiChannels()[0].osi_version.empty());
    EXPECT_EQ(mcap.OsiChannels()[0].osi_version.find('.'), 1U);  // e.g. "3.8.0"
}

TEST(McapTraceWriterTest, WritingAfterCloseFails) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    writer.Close();
    const std::string message = SensorViewAt(1);
    EXPECT_THROW(writer.Write(message.data(), message.size()), TraceError);
}

TEST(McapTraceWriterTest, AMessageWithoutDataIsRejected) {
    const test::TempDirectory directory;
    McapTraceWriter writer(directory.Path(), Parts(), "sv");
    EXPECT_THROW(writer.Write(nullptr, 1), TraceError);
    EXPECT_EQ(writer.FrameCount(), 0U);
}

TEST(McapTraceWriterTest, TheSchemaIsADescriptorSetWithAllImports) {
    google::protobuf::FileDescriptorSet set;
    ASSERT_TRUE(set.ParseFromString(OsiSchemaData(OsiMessageType::kGroundTruth)));
    ASSERT_GT(set.file_size(), 1);
    EXPECT_EQ(set.file(set.file_size() - 1).name(), osi3::GroundTruth::descriptor()->file()->name());
    // Dependencies come first, so the set builds a pool in its order.
    google::protobuf::DescriptorPool pool;
    std::set<std::string> names;
    for (const auto& file : set.file()) {
        EXPECT_TRUE(names.insert(file.name()).second) << file.name();
        ASSERT_NE(pool.BuildFile(file), nullptr) << file.name();
    }
    EXPECT_NE(pool.FindMessageTypeByName("osi3.GroundTruth"), nullptr);
}

TEST(McapTraceWriterTest, EveryMessageTypeHasASchema) {
    for (const OsiMessageType type : kAllOsiMessageTypes) {
        google::protobuf::FileDescriptorSet set;
        ASSERT_TRUE(set.ParseFromString(OsiSchemaData(type))) << ToString(type);
        google::protobuf::DescriptorPool pool;
        for (const auto& file : set.file()) {
            ASSERT_NE(pool.BuildFile(file), nullptr);
        }
        EXPECT_NE(pool.FindMessageTypeByName("osi3." + std::string(ToString(type))), nullptr) << ToString(type);
    }
}

TEST(McapTraceWriterTest, ConvertsTimestampsOfFileNamesToIsoDateTimes) {
    EXPECT_EQ(IsoDateTime("20261113T101500Z"), "2026-11-13T10:15:00Z");
    EXPECT_EQ(IsoDateTime(""), "");
    EXPECT_EQ(IsoDateTime("20261113T1015Z"), "");
    EXPECT_EQ(IsoDateTime("2026111xT101500Z"), "");
}

TEST(CreateTraceFileWriterTest, TheFormatChoosesTheWriter) {
    const test::TempDirectory directory;
    TraceFileNameParts parts = Parts();
    const auto mcap = CreateTraceFileWriter(directory.Path(), parts, "sv");
    EXPECT_EQ(mcap->Path().extension(), ".mcap");
    parts.format = TraceFileFormat::kBinary;
    parts.custom = "binary";
    const auto binary = CreateTraceFileWriter(directory.Path(), parts, "sv");
    EXPECT_EQ(binary->Path().extension(), ".osi");
}

}  // namespace
}  // namespace vecosim::osi
