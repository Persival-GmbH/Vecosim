// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_trace_reader.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "osi_groundtruth.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/trace_reader.h"
#include "osi/trace_writer.h"
#include "support/mcap_file_writer.h"
#include "support/temp_directory.h"

namespace vecosim::osi {
namespace {

using test::McapTestFile;
using test::OsiTestChannel;

std::filesystem::path Fixture(const std::string& name) { return std::filesystem::path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "mcap" / name; }

std::string SensorView(const std::int64_t seconds, const std::uint64_t host_vehicle) {
    osi3::SensorView view;
    view.mutable_version()->set_version_major(3);
    view.mutable_timestamp()->set_seconds(seconds);
    view.mutable_host_vehicle_id()->set_value(host_vehicle);
    return view.SerializeAsString();
}

std::string GroundTruth(const std::int64_t seconds, const std::uint64_t host_vehicle) {
    osi3::GroundTruth truth;
    truth.mutable_timestamp()->set_seconds(seconds);
    truth.mutable_host_vehicle_id()->set_value(host_vehicle);
    return truth.SerializeAsString();
}

std::string Reverse(const std::string_view text) { return {text.rbegin(), text.rend()}; }

// SensorView 1 to 4 and GroundTruth 11 and 12 in two "reversed" chunks, and SensorView 5 outside the chunks.
McapTestFile TwoChannels() {
    McapTestFile file;
    file.channels.push_back(OsiTestChannel(1, "Sensor", "SensorView"));
    file.channels.push_back(OsiTestChannel(2, "Truth", "GroundTruth"));
    file.chunks.push_back({{1, 1, SensorView(1, 1)}, {2, 1, GroundTruth(1, 11)}, {1, 2, SensorView(2, 2)}});
    file.chunks.push_back({{1, 3, SensorView(3, 3)}, {2, 3, GroundTruth(3, 12)}, {1, 4, SensorView(4, 4)}});
    file.loose_messages.push_back({1, 5, SensorView(5, 5)});
    file.compression = "reverse";
    file.compress = Reverse;
    return file;
}

McapDecompressor ReverseDecompressor(int* calls = nullptr) {
    return [calls](const std::string&, const std::string_view compressed, std::uint64_t) {
        if (calls != nullptr) {
            ++*calls;
        }
        return Reverse(compressed);
    };
}

class McapTraceReaderTest : public ::testing::Test {
   protected:
    [[nodiscard]] std::filesystem::path Write(const McapTestFile& file, const std::string& name = "trace.mcap") const {
        const std::filesystem::path path = temp_.Path() / name;
        test::WriteMcapFile(path, file);
        return path;
    }

   private:
    test::TempDirectory temp_;
};

TEST_F(McapTraceReaderTest, ReadsTheFramesOfTheChosenChannelInAnyOrder) {
    int decompressions = 0;
    McapTraceReader reader(Write(TwoChannels()), "Sensor", ReverseDecompressor(&decompressions));
    EXPECT_EQ(reader.MessageType(), OsiMessageType::kSensorView);
    EXPECT_EQ(reader.Channel().topic, "Sensor");
    ASSERT_EQ(reader.FrameCount(), 5U);
    EXPECT_EQ(decompressions, 2);  // indexing decompresses every chunk once
    EXPECT_FALSE(reader.HasTruncatedTail());

    EXPECT_EQ(reader.ReadFrame(4).sensor_view(0).host_vehicle_id().value(), 5U);
    EXPECT_EQ(reader.ReadFrame(0).sensor_view(0).host_vehicle_id().value(), 1U);
    EXPECT_EQ(reader.ReadFrame(1).sensor_view(0).host_vehicle_id().value(), 2U);  // same chunk: no decompression
    EXPECT_EQ(decompressions, 3);
    EXPECT_EQ(reader.ReadFrame(3).sensor_view(0).host_vehicle_id().value(), 4U);
    EXPECT_EQ(decompressions, 4);
    EXPECT_THROW(reader.ReadFrame(5), std::out_of_range);
}

TEST_F(McapTraceReaderTest, HeadersAreScannedWhileIndexing) {
    McapTraceReader reader(Write(TwoChannels()), "Truth", ReverseDecompressor());
    EXPECT_EQ(reader.MessageType(), OsiMessageType::kGroundTruth);
    ASSERT_EQ(reader.FrameCount(), 2U);
    EXPECT_EQ(reader.ReadHeader(1).timestamp, 3'000'000'000);
    // GroundTruth is normalized into SensorData.
    EXPECT_EQ(reader.ReadFrame(1).sensor_view(0).global_ground_truth().host_vehicle_id().value(), 12U);
    EXPECT_EQ(osi3::GroundTruth().ParseFromString(reader.ReadMessage(0)), true);
}

TEST_F(McapTraceReaderTest, AMessageThatIsNoOsiMessageHasNoHeader) {
    McapTestFile file;
    file.channels.push_back(OsiTestChannel(1, "Sensor", "SensorView"));
    file.loose_messages.push_back({1, 1, SensorView(1, 1)});
    file.loose_messages.push_back({1, 2, std::string("\xFF\xFF\xFF", 3)});
    McapTraceReader reader(Write(file), "", {});
    ASSERT_EQ(reader.FrameCount(), 2U);
    EXPECT_NO_THROW(reader.ReadHeader(0));
    EXPECT_THROW(reader.ReadHeader(1), TraceError);
    EXPECT_THROW(reader.ReadFrame(1), TraceError);
}

TEST_F(McapTraceReaderTest, SeveralChannelsNeedATopic) {
    const std::filesystem::path path = Write(TwoChannels());
    EXPECT_THROW(McapTraceReader(path, "", ReverseDecompressor()), TraceError);
    try {
        const McapTraceReader reader(path, "Other", ReverseDecompressor());
        FAIL() << "no error";
    } catch (const TraceError& error) {
        EXPECT_NE(std::string(error.what()).find(path.u8string()), std::string::npos) << error.what();
    }
}

TEST_F(McapTraceReaderTest, IndexingStopsWhenCancelled) {
    int asked = 0;
    const McapTraceReader reader(Write(TwoChannels()), "Sensor", ReverseDecompressor(), [&asked] { return ++asked > 2; });
    EXPECT_EQ(reader.FrameCount(), 2U);
}

TEST_F(McapTraceReaderTest, ReadsTheFixtureOfAnotherWriter) {
    McapTraceReader reader(Fixture("sv_none.mcap"), "", {});
    ASSERT_EQ(reader.FrameCount(), 5U);
    EXPECT_EQ(reader.ReadHeader(4).timestamp, 10'400'000'000);
    EXPECT_EQ(reader.ReadFrame(2).sensor_view(0).host_vehicle_id().value(), 3U);
}

TEST_F(McapTraceReaderTest, OpenTraceFrameReaderChoosesTheReaderByExtension) {
    const std::filesystem::path mcap = Write(TwoChannels(), "trace.MCAP");
    const std::unique_ptr<TraceFrameReader> mcap_reader = OpenTraceFrameReader(mcap, OsiMessageType::kSensorData, "Truth", ReverseDecompressor());
    EXPECT_EQ(mcap_reader->MessageType(), OsiMessageType::kGroundTruth);  // the channel's type, not the given one
    EXPECT_EQ(mcap_reader->FrameCount(), 2U);

    const test::TempDirectory directory;
    TraceWriter writer(directory.Path(), TraceFileNameParts {"20261113T101500Z", OsiMessageType::kSensorView, "3.8.0", "3.21.12", std::nullopt, "x"});
    const std::string message = SensorView(1, 1);
    writer.Write(message.data(), message.size());
    const std::filesystem::path binary = writer.Close();
    const std::unique_ptr<TraceFrameReader> binary_reader = OpenTraceFrameReader(binary, OsiMessageType::kSensorView, "ignored", {});
    EXPECT_EQ(binary_reader->FrameCount(), 1U);
    EXPECT_EQ(binary_reader->MessageType(), OsiMessageType::kSensorView);
}

TEST_F(McapTraceReaderTest, OpenTraceFrameReaderRecognizesAMultiChannelTraceWithoutExtension) {
    const std::filesystem::path mcap = Write(TwoChannels(), "recording");
    const std::unique_ptr<TraceFrameReader> reader = OpenTraceFrameReader(mcap, OsiMessageType::kSensorData, "Truth", ReverseDecompressor());
    EXPECT_EQ(reader->MessageType(), OsiMessageType::kGroundTruth);
    EXPECT_EQ(reader->FrameCount(), 2U);
}

TEST_F(McapTraceReaderTest, IsMcapFileLooksAtTheExtensionOrTheFirstBytes) {
    EXPECT_TRUE(IsMcapFile(Write(TwoChannels(), "recording")));
    EXPECT_TRUE(IsMcapFile("missing.mcap"));  // the extension is enough
    EXPECT_FALSE(IsMcapFile("missing"));
    const test::TempDirectory directory;
    const std::filesystem::path short_file = directory.Path() / "short";
    std::ofstream(short_file, std::ios::binary) << "\x89MCAP";
    EXPECT_FALSE(IsMcapFile(short_file));
    const std::filesystem::path binary = directory.Path() / "binary";
    std::ofstream(binary, std::ios::binary) << SensorView(1, 1);
    EXPECT_FALSE(IsMcapFile(binary));
}

TEST(IsMcapPathTest, ComparesTheExtensionInAnyCase) {
    EXPECT_TRUE(IsMcapPath("a/b.mcap"));
    EXPECT_TRUE(IsMcapPath("b.McAp"));
    EXPECT_FALSE(IsMcapPath("b.osi"));
    EXPECT_FALSE(IsMcapPath("mcap"));
}

}  // namespace
}  // namespace vecosim::osi
