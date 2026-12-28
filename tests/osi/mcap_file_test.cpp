// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_file.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/trace_reader.h"
#include "support/mcap_file_writer.h"
#include "support/temp_directory.h"

namespace vecosim::osi {

namespace {

using test::McapTestChannel;
using test::McapTestFile;
using test::OsiTestChannel;

std::filesystem::path Fixture(const std::string& name) { return std::filesystem::path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "mcap" / name; }

// A file with a SensorView channel (id 1), a GroundTruth channel (id 2) and a JSON channel (id 3), messages in two
// chunks and one outside the chunks.
McapTestFile ThreeChannels() {
    McapTestFile file;
    file.channels.push_back(OsiTestChannel(1, "Sensor.OSMPSensorViewIn", "SensorView"));
    file.channels.push_back(OsiTestChannel(2, "Truth", "GroundTruth"));
    McapTestChannel json;
    json.id = 3;
    json.topic = "/diagnostics";
    json.schema_name = "Diagnostics";
    json.schema_encoding = "jsonschema";
    json.message_encoding = "json";
    file.channels.push_back(json);
    file.chunks.push_back({{1, 10, "sv1"}, {2, 10, "gt1"}, {3, 10, "{}"}, {1, 20, "sv2"}});
    file.chunks.push_back({{1, 30, "sv3"}, {2, 30, "gt2"}});
    file.loose_messages.push_back({1, 40, "sv4"});
    return file;
}

std::vector<std::string> ReadAll(McapFile& file, const std::set<std::uint16_t>& channels) {
    std::vector<std::string> data;
    while (std::optional<McapMessage> message = file.NextMessage(channels)) {
        data.push_back(message->data);
    }
    return data;
}

// Fake compression: the records reversed. Enough to check that the decompressor gets what the chunk stores.
std::string Reverse(std::string_view text) { return {text.rbegin(), text.rend()}; }

class McapFileTest : public ::testing::Test {
   protected:
    [[nodiscard]] std::filesystem::path Write(const McapTestFile& file) const {
        const std::filesystem::path path = temp_.Path() / "trace.mcap";
        test::WriteMcapFile(path, file);
        return path;
    }

    [[nodiscard]] std::filesystem::path WriteBytes(const std::string& bytes) const {
        const std::filesystem::path path = temp_.Path() / "broken.mcap";
        test::WriteBytes(path, bytes);
        return path;
    }

   private:
    test::TempDirectory temp_;
};

}  // namespace

TEST_F(McapFileTest, ReadsTheSchemasAndChannelsOfTheSummary) {
    McapTestFile file = ThreeChannels();
    file.profile = "osi";
    const McapFile mcap(Write(file));
    EXPECT_EQ(mcap.Profile(), "osi");
    ASSERT_EQ(mcap.Schemas().size(), 3U);
    EXPECT_EQ(mcap.Schemas()[0].name, "osi3.SensorView");
    ASSERT_EQ(mcap.Channels().size(), 3U);
    EXPECT_EQ(mcap.Channels()[0].topic, "Sensor.OSMPSensorViewIn");
    EXPECT_EQ(mcap.Channels()[0].metadata.at(std::string(kMcapOsiVersionKey)), "3.8.0");
    EXPECT_EQ(mcap.Channels()[2].message_encoding, "json");
}

TEST_F(McapFileTest, OsiChannelsAreProtobufChannelsWithAnOsiSchemaOfAKnownType) {
    McapTestFile file = ThreeChannels();
    file.channels.push_back(OsiTestChannel(4, "Future", "SomeFutureMessage"));
    McapTestChannel no_schema;
    no_schema.id = 5;
    no_schema.topic = "raw";
    file.channels.push_back(no_schema);
    McapTestChannel ros = OsiTestChannel(6, "ros", "SensorView");
    ros.schema_encoding = "ros2msg";
    file.channels.push_back(ros);
    const McapFile mcap(Write(file));

    const std::vector<McapOsiChannel> channels = mcap.OsiChannels();

    ASSERT_EQ(channels.size(), 2U);
    EXPECT_EQ(channels[0].topic, "Sensor.OSMPSensorViewIn");
    EXPECT_EQ(channels[0].type, OsiMessageType::kSensorView);
    EXPECT_EQ(channels[0].osi_version, "3.8.0");
    EXPECT_EQ(channels[1].type, OsiMessageType::kGroundTruth);
}

TEST_F(McapFileTest, ReadsTheMessagesOfTheChosenChannelsInFileOrder) {
    McapFile mcap(Write(ThreeChannels()));
    EXPECT_EQ(ReadAll(mcap, {1}), (std::vector<std::string> {"sv1", "sv2", "sv3", "sv4"}));
}

TEST_F(McapFileTest, MessagesCarryTheirChannelAndTimes) {
    McapFile mcap(Write(ThreeChannels()));
    const std::optional<McapMessage> first = mcap.NextMessage({2});
    ASSERT_TRUE(first);
    EXPECT_EQ(first->channel_id, 2);
    EXPECT_EQ(first->publish_time, 10U);
    EXPECT_EQ(first->log_time, 10U);
    EXPECT_EQ(first->data, "gt1");
    const std::optional<McapMessage> second = mcap.NextMessage({2});
    ASSERT_TRUE(second);
    EXPECT_EQ(second->data, "gt2");
    EXPECT_FALSE(mcap.NextMessage({2}));
    EXPECT_FALSE(mcap.NextMessage({2}));  // stays at the end
}

TEST_F(McapFileTest, CompressedChunksAreDecompressedWithTheDecompressor) {
    McapTestFile file = ThreeChannels();
    file.compression = "reverse";
    file.compress = Reverse;
    std::vector<std::uint64_t> sizes;
    McapFile mcap(Write(file), [&sizes](const std::string& compression, const std::string_view compressed, const std::uint64_t size) {
        EXPECT_EQ(compression, "reverse");
        sizes.push_back(size);
        return Reverse(compressed);
    });
    EXPECT_EQ(ReadAll(mcap, {1, 2}), (std::vector<std::string> {"sv1", "gt1", "sv2", "sv3", "gt2", "sv4"}));
    ASSERT_EQ(sizes.size(), 2U);
    EXPECT_GT(sizes[0], sizes[1]);
}

TEST_F(McapFileTest, ACompressedChunkWithoutDecompressorCannotBeRead) {
    McapTestFile file = ThreeChannels();
    file.compression = "zstd";
    file.compress = Reverse;
    McapFile mcap(Write(file));  // the summary is not compressed
    EXPECT_EQ(mcap.OsiChannels().size(), 2U);
    EXPECT_THROW(mcap.NextMessage({1}), TraceError);
}

TEST_F(McapFileTest, AFileWithoutMessagesHasNone) {
    McapTestFile file;
    file.channels.push_back(OsiTestChannel(1, "sv", "SensorView"));
    McapFile mcap(Write(file));
    EXPECT_FALSE(mcap.NextMessage({1}));
}

TEST_F(McapFileTest, AFileWithoutSummaryIsReadFromItsDataSection) {
    McapTestFile file = ThreeChannels();
    file.with_summary = false;
    McapFile mcap(Write(file));
    EXPECT_FALSE(mcap.IsIncomplete());
    ASSERT_EQ(mcap.OsiChannels().size(), 2U);
    EXPECT_EQ(mcap.OsiChannels()[0].topic, "Sensor.OSMPSensorViewIn");
    EXPECT_EQ(mcap.OsiChannels()[0].osi_version, "3.8.0");
    EXPECT_EQ(ReadAll(mcap, {1}), (std::vector<std::string> {"sv1", "sv2", "sv3", "sv4"}));
    EXPECT_FALSE(mcap.HasTruncatedTail());
}

// The end of the first chunk record of ThreeChannels() in its bytes.
std::size_t FirstChunkEnd() {
    McapTestFile first_chunk = ThreeChannels();
    first_chunk.chunks.resize(1);
    first_chunk.loose_messages.clear();
    first_chunk.with_summary = false;
    constexpr std::size_t kDataEndSize = 9 + 4;
    constexpr std::size_t kFooterSize = 9 + 20;
    return test::McapFileBytes(first_chunk).size() - kDataEndSize - kFooterSize - test::kMcapTestMagic.size();
}

TEST_F(McapFileTest, AnIncompleteFileIsReadUpToItsLastCompleteRecord) {
    const std::string bytes = test::McapFileBytes(ThreeChannels());
    // Cut inside the second chunk, as a crash while writing it would.
    McapFile mcap(WriteBytes(bytes.substr(0, FirstChunkEnd() + 5)));
    EXPECT_TRUE(mcap.IsIncomplete());
    ASSERT_EQ(mcap.OsiChannels().size(), 2U);
    EXPECT_EQ(ReadAll(mcap, {1}), (std::vector<std::string> {"sv1", "sv2"}));
    EXPECT_TRUE(mcap.HasTruncatedTail());
}

TEST_F(McapFileTest, AnIncompleteFileCutBetweenRecordsHasNoTruncatedTail) {
    const std::string bytes = test::McapFileBytes(ThreeChannels());
    McapFile mcap(WriteBytes(bytes.substr(0, FirstChunkEnd())));
    EXPECT_TRUE(mcap.IsIncomplete());
    EXPECT_EQ(ReadAll(mcap, {2}), (std::vector<std::string> {"gt1"}));
    EXPECT_FALSE(mcap.HasTruncatedTail());
}

TEST_F(McapFileTest, AFileCutBeforeItsFirstChannelHasNoChannels) {
    const std::string bytes = test::McapFileBytes(ThreeChannels());
    McapFile mcap(WriteBytes(bytes.substr(0, FirstChunkEnd() - 1)));
    EXPECT_TRUE(mcap.OsiChannels().empty());
    EXPECT_FALSE(mcap.NextMessage({1}));
}

TEST_F(McapFileTest, AnIncompleteFileFindsChannelsFirstDefinedInALaterChunk) {
    McapTestFile file = ThreeChannels();
    file.definitions_on_first_use = true;  // GroundTruth (id 2) is first used, and defined, in the second chunk
    file.chunks.front() = {{1, 10, "sv1"}};
    std::string bytes = test::McapFileBytes(file);
    bytes.resize(bytes.size() - test::kMcapTestMagic.size());  // a crash before the end
    McapFile mcap(WriteBytes(bytes));
    EXPECT_TRUE(mcap.IsIncomplete());
    ASSERT_EQ(mcap.OsiChannels().size(), 2U);
    EXPECT_EQ(mcap.OsiChannels()[1].topic, "Truth");
    EXPECT_EQ(ReadAll(mcap, {2}), (std::vector<std::string> {"gt2"}));
}

TEST_F(McapFileTest, ASummaryWithoutChannelsIsCompletedFromTheDataSection) {
    McapTestFile file = ThreeChannels();
    file.summary_with_definitions = false;
    file.definitions_on_first_use = true;
    McapFile mcap(Write(file));
    EXPECT_FALSE(mcap.IsIncomplete());
    ASSERT_EQ(mcap.OsiChannels().size(), 2U);
    EXPECT_EQ(ReadAll(mcap, {1}), (std::vector<std::string> {"sv1", "sv2", "sv3", "sv4"}));
}

TEST_F(McapFileTest, AnIncompleteCompressedFileIsScannedWithTheDecompressor) {
    McapTestFile file = ThreeChannels();
    file.compression = "reverse";
    file.compress = Reverse;
    std::string bytes = test::McapFileBytes(file);
    bytes.resize(bytes.size() - test::kMcapTestMagic.size());
    const std::filesystem::path path = WriteBytes(bytes);
    EXPECT_THROW(McapFile {path}, TraceError);  // the channels are only in the compressed chunks
    const McapFile mcap(path, [](const std::string&, const std::string_view compressed, std::uint64_t) { return Reverse(compressed); });
    EXPECT_EQ(mcap.OsiChannels().size(), 2U);
}

TEST_F(McapFileTest, OtherFilesAreRejected) {
    EXPECT_THROW(McapFile {WriteBytes("")}, TraceError);
    EXPECT_THROW(McapFile {WriteBytes(std::string(64, 'x'))}, TraceError);
    const std::string valid = test::McapFileBytes(ThreeChannels());
    EXPECT_THROW(McapFile {WriteBytes(valid.substr(0, test::kMcapTestMagic.size() + 4))}, TraceError);  // cut in the header
    EXPECT_THROW(McapFile {std::filesystem::path("does/not/exist.mcap")}, TraceError);
}

TEST_F(McapFileTest, MessagesAreReadAgainAtTheirLocations) {
    McapFile mcap(Write(ThreeChannels()));
    std::vector<McapMessageLocation> locations;
    McapMessageLocation location;
    while (mcap.NextMessage({1}, &location)) {
        locations.push_back(location);
    }
    ASSERT_EQ(locations.size(), 4U);
    EXPECT_TRUE(locations[0].offset_in_chunk);
    EXPECT_FALSE(locations[3].offset_in_chunk);  // the message outside the chunks
    EXPECT_EQ(mcap.ReadMessageAt(locations[3]).data, "sv4");
    EXPECT_EQ(mcap.ReadMessageAt(locations[0]).data, "sv1");
    EXPECT_EQ(mcap.ReadMessageAt(locations[2]).data, "sv3");
    EXPECT_EQ(mcap.ReadMessageAt(locations[1]).data, "sv2");
    EXPECT_EQ(mcap.ReadMessageAt(locations[1]).publish_time, 20U);
}

TEST_F(McapFileTest, ReadingAtAWrongLocationIsReported) {
    McapFile mcap(Write(ThreeChannels()));
    McapMessageLocation location;
    ASSERT_TRUE(mcap.NextMessage({1}, &location));
    EXPECT_THROW(mcap.ReadMessageAt(McapMessageLocation {0, std::nullopt}), TraceError);
    EXPECT_THROW(mcap.ReadMessageAt(McapMessageLocation {location.record_offset, std::nullopt}), TraceError);  // a chunk, no message
    EXPECT_THROW(mcap.ReadMessageAt(McapMessageLocation {location.record_offset, 1'000'000}), TraceError);
}

TEST_F(McapFileTest, ARecordReachingBeyondTheDataSectionIsReported) {
    std::string bytes = test::McapFileBytes(ThreeChannels());
    // The length field of the first chunk record: after the magic, the header record and the chunk's opcode.
    const std::size_t header_size = 9 + test::McapBytes().String("").String("vecosim-test").Bytes().size();
    const std::size_t length_offset = test::kMcapTestMagic.size() + header_size + 1;
    for (std::size_t i = 0; i < 8; ++i) {
        bytes[length_offset + i] = static_cast<char>(0x7F);
    }
    McapFile mcap(WriteBytes(bytes));
    EXPECT_THROW(mcap.NextMessage({1}), TraceError);
}

TEST_F(McapFileTest, ATruncatedRecordInAChunkIsReported) {
    McapTestFile file = ThreeChannels();
    file.compression = "cut";
    file.compress = [](const std::string_view records) { return std::string(records); };
    // The decompressor drops the last bytes, so the last message record of the first chunk is truncated.
    McapFile mcap(Write(file), [](const std::string&, const std::string_view compressed, std::uint64_t) { return std::string(compressed.substr(0, compressed.size() - 2)); });
    EXPECT_THROW(ReadAll(mcap, {1}), TraceError);
}

TEST(SelectOsiChannelTest, TheOnlyChannelIsPlayedWithoutATopic) {
    const McapOsiChannel channel = SelectOsiChannel({McapOsiChannel {7, "sv", OsiMessageType::kSensorView, ""}}, "");
    EXPECT_EQ(channel.id, 7);
}

TEST(SelectOsiChannelTest, ATopicChoosesAmongSeveralChannels) {
    const std::vector<McapOsiChannel> channels {{1, "sv", OsiMessageType::kSensorView, ""}, {2, "gt", OsiMessageType::kGroundTruth, ""}};
    EXPECT_EQ(SelectOsiChannel(channels, "gt").id, 2);
}

TEST(SelectOsiChannelTest, SeveralChannelsNeedATopicAndTheMessageListsThem) {
    const std::vector<McapOsiChannel> channels {{1, "sv", OsiMessageType::kSensorView, ""}, {2, "gt", OsiMessageType::kGroundTruth, ""}};
    try {
        SelectOsiChannel(channels, "");
        FAIL() << "no error";
    } catch (const TraceError& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("\"sv\" (SensorView)"), std::string::npos) << message;
        EXPECT_NE(message.find("\"gt\" (GroundTruth)"), std::string::npos) << message;
    }
    EXPECT_THROW(SelectOsiChannel(channels, "other"), TraceError);
    EXPECT_THROW(SelectOsiChannel({}, ""), TraceError);
}

// The fixtures were written by ASAM's own OSI trace writer (tests/data/mcap/generate_fixtures.py).
TEST(McapFixtureTest, ReadsAnUncompressedOsiTraceOfAnotherWriter) {
    McapFile mcap(Fixture("sv_none.mcap"));
    const std::vector<McapOsiChannel> channels = mcap.OsiChannels();
    ASSERT_EQ(channels.size(), 1U);
    EXPECT_EQ(channels[0].topic, "Esmini.OSMPSensorViewOut");
    EXPECT_EQ(channels[0].type, OsiMessageType::kSensorView);
    EXPECT_EQ(channels[0].osi_version, "3.8.0");
    std::vector<std::uint64_t> host_vehicles;
    std::vector<std::uint64_t> times;
    while (std::optional<McapMessage> message = mcap.NextMessage({channels[0].id})) {
        osi3::SensorView view;
        ASSERT_TRUE(view.ParseFromString(message->data));
        host_vehicles.push_back(view.host_vehicle_id().value());
        times.push_back(message->publish_time);
    }
    EXPECT_EQ(host_vehicles, (std::vector<std::uint64_t> {1, 2, 3, 4, 5}));
    EXPECT_EQ(times.front(), 10'000'000'000U);
    EXPECT_EQ(times.back(), 10'400'000'000U);
}

TEST(McapFixtureTest, TheSummaryOfACompressedTraceIsReadWithoutDecompressor) {
    const McapFile mcap(Fixture("sv_gt_zstd.mcap"));
    const std::vector<McapOsiChannel> channels = mcap.OsiChannels();
    ASSERT_EQ(channels.size(), 2U);
    EXPECT_EQ(channels[1].topic, "Esmini.OSMPGroundTruth");
    EXPECT_EQ(channels[1].type, OsiMessageType::kGroundTruth);
}

}  // namespace vecosim::osi
