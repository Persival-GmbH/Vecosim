// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/message_header.h"

#include <string>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/osi_normalization.h"
#include "support/trace_file_writer.h"

namespace vecosim::osi {
namespace {

constexpr int kLargePointCount = 5000;

std::optional<MessageHeader> Scan(const std::string& bytes, const OsiMessageType type) { return ScanMessageHeader(bytes.data(), bytes.size(), type); }

// Expects the scan to agree with a full parse of the message.
void ExpectSameAsFullParse(const std::string& bytes, const OsiMessageType type) {
    const auto sensor_data = ParseNormalized(bytes.data(), bytes.size(), type);
    ASSERT_TRUE(sensor_data);
    const auto header = Scan(bytes, type);
    ASSERT_TRUE(header);
    EXPECT_EQ(header->timestamp, OriginalTimestampOf(*sensor_data, type));
    EXPECT_EQ(header->version.SerializeAsString(), OriginalVersionOf(*sensor_data, type)->SerializeAsString());
}

// Raw protobuf fields with field numbers unknown to all three message types.
std::string UnknownFields() {
    return std::string("\xc8\x3e\x96\x01", 4)                     // field 1001, varint 150
           + std::string("\xd1\x3e", 2) + std::string(8, '\x01')  // field 1002, fixed64
           + std::string("\xdd\x3e", 2) + std::string(4, '\x02')  // field 1003, fixed32
           + std::string("\xe2\x3e\x03", 3) + "abc"               // field 1004, length-delimited
           + std::string("\xeb\x3e\x08\x07\xec\x3e", 6);          // field 1005, group with a varint field 1
}

std::string SensorDataHeaderBytes(const std::int64_t seconds, const std::uint32_t minor_version) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_version()->set_version_major(3);
    sensor_data.mutable_version()->set_version_minor(minor_version);
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    sensor_data.mutable_timestamp()->set_nanos(250);
    return sensor_data.SerializeAsString();
}

TEST(MessageHeaderTest, ReadsSensorDataHeader) {
    const std::string bytes = SensorDataHeaderBytes(4, 7);

    const auto header = Scan(bytes, OsiMessageType::kSensorData);

    ASSERT_TRUE(header);
    EXPECT_EQ(header->timestamp, 4'000'000'250);
    EXPECT_EQ(header->version.version_major(), 3U);
    EXPECT_EQ(header->version.version_minor(), 7U);
}

TEST(MessageHeaderTest, ReadsSensorViewHeader) {
    osi3::SensorView sensor_view;
    sensor_view.mutable_version()->set_version_minor(6);
    sensor_view.mutable_timestamp()->set_seconds(1);
    sensor_view.mutable_global_ground_truth()->mutable_timestamp()->set_seconds(99);

    const auto header = Scan(sensor_view.SerializeAsString(), OsiMessageType::kSensorView);

    ASSERT_TRUE(header);
    EXPECT_EQ(header->timestamp, 1'000'000'000);
    EXPECT_EQ(header->version.version_minor(), 6U);
}

TEST(MessageHeaderTest, ReadsGroundTruthHeader) {
    osi3::GroundTruth ground_truth;
    ground_truth.mutable_version()->set_version_major(3);
    ground_truth.mutable_timestamp()->set_seconds(2);
    ground_truth.mutable_timestamp()->set_nanos(500);
    ground_truth.add_moving_object()->mutable_id()->set_value(7);
    const std::string bytes = ground_truth.SerializeAsString();

    const auto header = Scan(bytes, OsiMessageType::kGroundTruth);

    ASSERT_TRUE(header);
    EXPECT_EQ(header->timestamp, 2'000'000'500);
    ExpectSameAsFullParse(bytes, OsiMessageType::kGroundTruth);
}

TEST(MessageHeaderTest, ReportsMissingTimestampAndDefaultVersion) {
    const std::string bytes = test::SensorDataWithPointCloud(3).SerializeAsString();

    const auto header = Scan(bytes, OsiMessageType::kSensorData);

    ASSERT_TRUE(header);
    EXPECT_FALSE(header->timestamp);
    EXPECT_EQ(header->version.version_major(), 0U);
    ExpectSameAsFullParse(bytes, OsiMessageType::kSensorData);
}

TEST(MessageHeaderTest, AcceptsEmptyMessage) {
    const auto header = Scan("", OsiMessageType::kSensorData);

    ASSERT_TRUE(header);
    EXPECT_FALSE(header->timestamp);
}

TEST(MessageHeaderTest, IgnoresInvalidTimestamp) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_nanos(1'000'000'000);

    const auto header = Scan(sensor_data.SerializeAsString(), OsiMessageType::kSensorData);

    ASSERT_TRUE(header);
    EXPECT_FALSE(header->timestamp);
}

TEST(MessageHeaderTest, SkipsUnknownFields) {
    const std::string bytes = UnknownFields() + SensorDataHeaderBytes(5, 8) + UnknownFields();

    EXPECT_EQ(Scan(bytes, OsiMessageType::kSensorData)->timestamp, 5'000'000'250);
    ExpectSameAsFullParse(bytes, OsiMessageType::kSensorData);
}

TEST(MessageHeaderTest, FindsTimestampAfterLargeField) {
    // Concatenated messages merge, so the point cloud comes before the header fields here.
    const std::string bytes = test::SensorDataWithPointCloud(kLargePointCount).SerializeAsString() + SensorDataHeaderBytes(6, 8);

    EXPECT_EQ(Scan(bytes, OsiMessageType::kSensorData)->timestamp, 6'000'000'250);
    ExpectSameAsFullParse(bytes, OsiMessageType::kSensorData);
}

TEST(MessageHeaderTest, MergesRepeatedHeaderFieldsLikeFullParse) {
    osi3::SensorData later;
    later.mutable_timestamp()->set_seconds(9);
    const std::string bytes = SensorDataHeaderBytes(5, 8) + later.SerializeAsString();

    // The later seconds win; the nanos of the first occurrence remain.
    EXPECT_EQ(Scan(bytes, OsiMessageType::kSensorData)->timestamp, 9'000'000'250);
    ExpectSameAsFullParse(bytes, OsiMessageType::kSensorData);
}

TEST(MessageHeaderTest, SkipsHeaderFieldWithUnexpectedWireType) {
    // Field 2 (timestamp) as varint: an unknown field to the full parser.
    const std::string bytes = std::string("\x10\x05", 2);

    EXPECT_FALSE(Scan(bytes, OsiMessageType::kSensorData)->timestamp);
    ExpectSameAsFullParse(bytes, OsiMessageType::kSensorData);
}

TEST(MessageHeaderTest, RejectsTruncatedMessage) {
    const std::string bytes = SensorDataHeaderBytes(5, 8) + test::SensorDataWithPointCloud(10).SerializeAsString();

    for (const std::size_t cut : {std::size_t {1}, std::size_t {3}, bytes.size() - 1}) {
        EXPECT_FALSE(Scan(bytes.substr(0, cut), OsiMessageType::kSensorData)) << "cut at " << cut;
    }
}

TEST(MessageHeaderTest, RejectsCorruptData) {
    EXPECT_FALSE(Scan(std::string("\xff\xff\xff\xff\x0f", 5), OsiMessageType::kSensorData));  // invalid wire type
    EXPECT_FALSE(Scan(std::string("\x00", 1), OsiMessageType::kSensorData));                  // tag 0
    EXPECT_FALSE(Scan(std::string("\x0c", 1), OsiMessageType::kSensorData));                  // end group without start
    EXPECT_FALSE(Scan(std::string("\x0b\x08\x01", 3), OsiMessageType::kSensorData));          // unterminated group
    EXPECT_FALSE(Scan(std::string("\x12\x7f\x08\x01", 4), OsiMessageType::kSensorData));      // timestamp longer than the data
    EXPECT_FALSE(Scan(std::string("\x12\x02\xff\xff", 4), OsiMessageType::kSensorData));      // corrupt timestamp contents
}

}  // namespace
}  // namespace vecosim::osi
