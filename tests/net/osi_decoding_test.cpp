// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/osi_decoding.h"

#include <cstdint>
#include <memory>
#include <string>
#include <variant>

#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "support/collecting_reporter.h"

namespace vecosim::net {
namespace {

constexpr std::int64_t kSeconds = 2;
constexpr std::uint32_t kNanos = 500;

std::string SensorViewWithVersion(const std::uint32_t minor) {
    osi3::SensorView sensor_view;
    sensor_view.mutable_version()->set_version_major(3);
    sensor_view.mutable_version()->set_version_minor(minor);
    sensor_view.mutable_timestamp()->set_seconds(kSeconds);
    sensor_view.mutable_timestamp()->set_nanos(kNanos);
    sensor_view.mutable_global_ground_truth()->add_moving_object()->mutable_id()->set_value(7);
    return sensor_view.SerializeAsString();
}

class DecodeAndNormalizeTest : public ::testing::Test {
   protected:
    std::variant<DecodedMessage, DecodeError> Decode(const std::string& bytes, const osi::OsiMessageType type = osi::OsiMessageType::kSensorView) {
        return DecodeAndNormalize(bytes, type, *pool_, version_check_, reporter_.reporter, "stream");
    }

    std::shared_ptr<osi::MessageArenaPool> pool_ = osi::MessageArenaPool::Create();
    VersionCheck version_check_;
    test::CollectingReporter reporter_;
};

// A SensorView becomes a SensorData that carries it, with the original timestamp.
TEST_F(DecodeAndNormalizeTest, NormalizesToSensorData) {
    const auto decoded = Decode(SensorViewWithVersion(5));

    ASSERT_TRUE(std::holds_alternative<DecodedMessage>(decoded));
    const auto& message = std::get<DecodedMessage>(decoded);
    ASSERT_NE(message.sensor_data, nullptr);
    ASSERT_EQ(message.sensor_data->sensor_view_size(), 1);
    EXPECT_EQ(message.sensor_data->sensor_view(0).global_ground_truth().moving_object(0).id().value(), 7U);
    EXPECT_EQ(message.timestamp, kSeconds * 1000000000 + kNanos);
}

TEST_F(DecodeAndNormalizeTest, RejectsEmptyAndUnreadableMessages) {
    EXPECT_EQ(std::get<DecodeError>(Decode("")), DecodeError::kEmpty);
    EXPECT_EQ(std::get<DecodeError>(Decode("\xff\xff\xff", osi::OsiMessageType::kSensorData)), DecodeError::kUnreadable);
    EXPECT_TRUE(version_check_.pending);
    EXPECT_TRUE(reporter_.sink->Reports().empty());
}

// The version is checked once, for the first decoded message, and again after a new request.
TEST_F(DecodeAndNormalizeTest, ChecksTheVersionWhenPending) {
    Decode(SensorViewWithVersion(5));
    Decode(SensorViewWithVersion(4));
    EXPECT_FALSE(version_check_.pending);
    ASSERT_EQ(reporter_.sink->Reports().size(), 1U);
    EXPECT_EQ(reporter_.sink->Reports().at(0).source, "stream");
    EXPECT_NE(reporter_.sink->Reports().at(0).message.find("3.5.0"), std::string::npos);

    version_check_.pending = true;
    Decode(SensorViewWithVersion(4));

    EXPECT_EQ(reporter_.sink->Reports().size(), 2U);
}

// The engine link decodes on worker threads and checks the version later, in receive order.
TEST_F(DecodeAndNormalizeTest, DecodesWithoutTheVersionCheck) {
    const auto only_decoded = net::Decode(SensorViewWithVersion(4), osi::OsiMessageType::kSensorView, *pool_);

    ASSERT_TRUE(std::holds_alternative<DecodedMessage>(only_decoded));
    EXPECT_TRUE(reporter_.sink->Reports().empty());
    CheckVersionIfPending(*std::get<DecodedMessage>(only_decoded).sensor_data, osi::OsiMessageType::kSensorView, version_check_, reporter_.reporter, "stream");
    EXPECT_FALSE(version_check_.pending);
    EXPECT_EQ(reporter_.sink->Reports().size(), 1U);
}

}  // namespace
}  // namespace vecosim::net
