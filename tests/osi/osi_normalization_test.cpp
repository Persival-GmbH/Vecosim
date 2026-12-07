// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/osi_normalization.h"

#include <limits>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::osi {
namespace {

constexpr std::uint64_t kObjectId = 7;

osi3::GroundTruth GroundTruthWithObject() {
    osi3::GroundTruth ground_truth;
    ground_truth.mutable_version()->set_version_major(3);
    ground_truth.mutable_timestamp()->set_seconds(2);
    ground_truth.mutable_timestamp()->set_nanos(500);
    ground_truth.add_moving_object()->mutable_id()->set_value(kObjectId);
    return ground_truth;
}

TEST(OsiNormalizationTest, WrapsGroundTruthIntoSensorView) {
    const std::string bytes = GroundTruthWithObject().SerializeAsString();

    const auto sensor_data = ParseNormalized(bytes.data(), bytes.size(), OsiMessageType::kGroundTruth);

    ASSERT_TRUE(sensor_data);
    const osi3::GroundTruth* ground_truth = GroundTruthOf(*sensor_data);
    ASSERT_NE(ground_truth, nullptr);
    EXPECT_EQ(ground_truth->moving_object(0).id().value(), kObjectId);
    EXPECT_EQ(OriginalTimestampOf(*sensor_data, OsiMessageType::kGroundTruth), 2'000'000'500);
    EXPECT_EQ(OriginalVersionOf(*sensor_data, OsiMessageType::kGroundTruth)->version_major(), 3U);
}

TEST(OsiNormalizationTest, CarriesSensorViewInSensorData) {
    osi3::SensorView sensor_view;
    sensor_view.mutable_timestamp()->set_seconds(1);
    *sensor_view.mutable_global_ground_truth() = GroundTruthWithObject();
    const std::string bytes = sensor_view.SerializeAsString();

    const auto sensor_data = ParseNormalized(bytes.data(), bytes.size(), OsiMessageType::kSensorView);

    ASSERT_TRUE(sensor_data);
    ASSERT_EQ(sensor_data->sensor_view_size(), 1);
    EXPECT_EQ(OriginalTimestampOf(*sensor_data, OsiMessageType::kSensorView), 1'000'000'000);
    EXPECT_EQ(GroundTruthOf(*sensor_data)->moving_object(0).id().value(), kObjectId);
}

TEST(OsiNormalizationTest, ParsesSensorDataAsIs) {
    osi3::SensorData original;
    original.mutable_timestamp()->set_seconds(3);
    original.mutable_version()->set_version_minor(8);
    const std::string bytes = original.SerializeAsString();

    const auto sensor_data = ParseNormalized(bytes.data(), bytes.size(), OsiMessageType::kSensorData);

    ASSERT_TRUE(sensor_data);
    EXPECT_EQ(OriginalTimestampOf(*sensor_data, OsiMessageType::kSensorData), 3'000'000'000);
    EXPECT_EQ(OriginalVersionOf(*sensor_data, OsiMessageType::kSensorData)->version_minor(), 8U);
    EXPECT_EQ(GroundTruthOf(*sensor_data), nullptr);
}

TEST(OsiNormalizationTest, RejectsInvalidData) {
    const std::string garbage = "\xff\xff\xff\xff not protobuf";

    EXPECT_FALSE(ParseNormalized(garbage.data(), garbage.size(), OsiMessageType::kSensorData));
}

TEST(OsiNormalizationTest, RejectsInvalidOrUnrepresentableTimestamps) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_nanos(-1);
    EXPECT_FALSE(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorData));

    sensor_data.mutable_timestamp()->set_nanos(1'000'000'000);
    EXPECT_FALSE(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorData));

    sensor_data.mutable_timestamp()->set_nanos(0);
    sensor_data.mutable_timestamp()->set_seconds(std::numeric_limits<std::int64_t>::min());
    EXPECT_FALSE(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorData));

    sensor_data.mutable_timestamp()->set_seconds(-5);
    EXPECT_EQ(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorData), -5'000'000'000);
}

TEST(OsiNormalizationTest, ReportsMissingTimestamp) {
    const osi3::SensorData sensor_data;

    EXPECT_FALSE(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorData));
    EXPECT_FALSE(OriginalTimestampOf(sensor_data, OsiMessageType::kSensorView));
    EXPECT_EQ(OriginalVersionOf(sensor_data, OsiMessageType::kGroundTruth), nullptr);
}

}  // namespace
}  // namespace vecosim::osi
