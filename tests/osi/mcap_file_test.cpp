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

TEST_F(McapFileTest, AFileWithoutSummaryIsRejected) {
    McapTestFile file = ThreeChannels();
    file.with_summary = false;
    try {
        const McapFile mcap(Write(file));
        FAIL() << "no error";
    } catch (const TraceError& error) {
        EXPECT_NE(std::string(error.what()).find("no summary"), std::string::npos) << error.what();
    }
}

TEST_F(McapFileTest, OtherFilesAreRejected) {
    EXPECT_THROW(McapFile {WriteBytes("")}, TraceError);
    EXPECT_THROW(McapFile {WriteBytes(std::string(64, 'x'))}, TraceError);
    const std::string valid = test::McapFileBytes(ThreeChannels());
    EXPECT_THROW(McapFile {WriteBytes(valid.substr(0, valid.size() - 1))}, TraceError);  // incomplete magic at the end
    EXPECT_THROW(McapFile {WriteBytes(valid.substr(0, valid.size() / 2))}, TraceError);  // cut in the middle
    EXPECT_THROW(McapFile {std::filesystem::path("does/not/exist.mcap")}, TraceError);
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
