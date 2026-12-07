// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_reader.h"

#include <gtest/gtest.h>

#include "osi/osi_normalization.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::osi {
namespace {

class TraceReaderTest : public testing::Test {
   protected:
    [[nodiscard]] std::filesystem::path TracePath() const { return directory_.Path() / "20260101T000000Z_sd_380_2112_3_test.osi"; }

   private:
    test::TempDirectory directory_;
};

TEST_F(TraceReaderTest, IndexesAllFrames) {
    test::WriteTraceFile(TracePath(), {test::SerializedSensorData(0, 1), test::SerializedSensorData(1, 2), test::SerializedSensorData(2, 3)});

    const TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_EQ(reader.FrameCount(), 3U);
    EXPECT_EQ(reader.MessageType(), OsiMessageType::kSensorData);
    EXPECT_FALSE(reader.HasTruncatedTail());
}

TEST_F(TraceReaderTest, ReadsFramesInAnyOrder) {
    test::WriteTraceFile(TracePath(), {test::SerializedSensorData(0, 1), test::SerializedSensorData(1, 2), test::SerializedSensorData(2, 3)});
    TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    const auto last = reader.ReadFrame(2);
    const auto first = reader.ReadFrame(0);

    EXPECT_EQ(GroundTruthOf(last)->moving_object(0).id().value(), 3U);
    EXPECT_EQ(GroundTruthOf(first)->moving_object(0).id().value(), 1U);
}

TEST_F(TraceReaderTest, NormalizesGroundTruthFrames) {
    osi3::GroundTruth ground_truth;
    ground_truth.add_stationary_object()->mutable_id()->set_value(5);
    test::WriteTraceFile(TracePath(), {ground_truth.SerializeAsString()});
    TraceReader reader(TracePath(), OsiMessageType::kGroundTruth);

    const auto frame = reader.ReadFrame(0);

    EXPECT_EQ(GroundTruthOf(frame)->stationary_object(0).id().value(), 5U);
}

TEST_F(TraceReaderTest, IgnoresTruncatedLastFrame) {
    // Length prefix announces 100 bytes, but only 3 follow.
    test::WriteTraceFile(TracePath(), {test::SerializedSensorData(0, 1)}, std::string("\x64\x00\x00\x00", 4) + "abc");

    const TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_EQ(reader.FrameCount(), 1U);
    EXPECT_TRUE(reader.HasTruncatedTail());
}

TEST_F(TraceReaderTest, IgnoresIncompleteLengthPrefix) {
    test::WriteTraceFile(TracePath(), {test::SerializedSensorData(0, 1)}, std::string("\x01\x00", 2));

    const TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_EQ(reader.FrameCount(), 1U);
    EXPECT_TRUE(reader.HasTruncatedTail());
}

TEST_F(TraceReaderTest, ThrowsForUnparsableFrame) {
    test::WriteTraceFile(TracePath(), {std::string("\xff\xff\xff\xff\x0f", 5)});
    TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_THROW(reader.ReadFrame(0), TraceError);
}

TEST_F(TraceReaderTest, ReadsHeadersOfFramesLargerThanOneReadChunk) {
    constexpr int kPointCount = 20000;
    osi3::SensorData large = test::SensorDataWithPointCloud(kPointCount);
    large.mutable_version()->set_version_minor(7);
    // Fields are serialized in field number order; appending the timestamp puts it behind the point cloud.
    osi3::SensorData timestamp_only;
    timestamp_only.mutable_timestamp()->set_seconds(8);
    const std::string late_timestamp = test::SensorDataWithPointCloud(kPointCount).SerializeAsString() + timestamp_only.SerializeAsString();
    test::WriteTraceFile(TracePath(), {large.SerializeAsString(), late_timestamp, test::SerializedSensorData(9, 1)});
    TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    const MessageHeader first = reader.ReadHeader(0);
    const MessageHeader second = reader.ReadHeader(1);
    const MessageHeader third = reader.ReadHeader(2);

    EXPECT_FALSE(first.timestamp);
    EXPECT_EQ(first.version.version_minor(), 7U);
    EXPECT_EQ(second.timestamp, 8'000'000'000);
    EXPECT_EQ(third.timestamp, 9'000'000'000);
    // Reading headers leaves the reader usable for whole frames.
    EXPECT_EQ(GroundTruthOf(reader.ReadFrame(2))->moving_object(0).id().value(), 1U);
}

TEST_F(TraceReaderTest, ThrowsForMalformedFrameHeader) {
    const std::string frame = test::SerializedSensorData(0, 1);
    // A frame whose last field claims more bytes than the frame has.
    test::WriteTraceFile(TracePath(), {std::string("\xff\xff\xff\xff\x0f", 5), frame + std::string("\x52\x10", 2), frame});
    TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_THROW(reader.ReadHeader(0), TraceError);
    EXPECT_THROW(reader.ReadHeader(1), TraceError);
    EXPECT_EQ(reader.ReadHeader(2).timestamp, 0);
}

TEST_F(TraceReaderTest, ThrowsForFrameIndexOutOfRange) {
    test::WriteTraceFile(TracePath(), {test::SerializedSensorData(0, 1)});
    TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_THROW(reader.ReadFrame(1), std::out_of_range);
    EXPECT_THROW(reader.ReadHeader(1), std::out_of_range);
}

TEST_F(TraceReaderTest, ThrowsForMissingFile) { EXPECT_THROW(TraceReader(TracePath(), OsiMessageType::kSensorData), TraceError); }

TEST_F(TraceReaderTest, AcceptsEmptyFile) {
    test::WriteTraceFile(TracePath(), {});

    const TraceReader reader(TracePath(), OsiMessageType::kSensorData);

    EXPECT_EQ(reader.FrameCount(), 0U);
    EXPECT_FALSE(reader.HasTruncatedTail());
}

}  // namespace
}  // namespace vecosim::osi
