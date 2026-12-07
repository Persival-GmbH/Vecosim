// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/point_cloud_style.h"

#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

std::vector<std::string> ChannelNames(const PointCloudKind kind) {
    std::vector<std::string> names;
    for (const PointChannel channel : ChannelsOf(kind)) {
        names.push_back(ChannelName(channel));
    }
    return names;
}

TEST(PointCloudStyleTest, OffersTheChannelsOfEachKindInOrder) {
    EXPECT_EQ(ChannelNames(PointCloudKind::kLidarDetection), (std::vector<std::string> {"Sensor ID", "Intensity", "Reflectivity", "Object ID", "Rel. radial velocity"}));
    EXPECT_EQ(ChannelNames(PointCloudKind::kRadarDetection), (std::vector<std::string> {"Sensor ID", "RCS", "Object ID", "Rel. radial velocity"}));
    EXPECT_EQ(ChannelNames(PointCloudKind::kLidarReflection), (std::vector<std::string> {"Signal strength", "Time of flight", "Doppler shift", "Object ID"}));
    EXPECT_EQ(ChannelNames(PointCloudKind::kRadarReflection), (std::vector<std::string> {"Signal strength", "Time of flight", "Doppler shift"}));
}

TEST(PointCloudStyleTest, TheDefaultChannelIsTheFirstThatIsNotSensorId) {
    EXPECT_EQ(DefaultChannel(PointCloudKind::kLidarDetection), PointChannel::kIntensity);
    EXPECT_EQ(DefaultChannel(PointCloudKind::kRadarDetection), PointChannel::kRcs);
    EXPECT_EQ(DefaultChannel(PointCloudKind::kLidarReflection), PointChannel::kSignalStrength);
    EXPECT_EQ(DefaultChannel(PointCloudKind::kRadarReflection), PointChannel::kSignalStrength);
}

TEST(PointCloudStyleTest, DefaultStyleIsVisibleWhiteFivePixelCircles) {
    const PointCloudStyle style = DefaultStyle(PointCloudKind::kRadarDetection);

    EXPECT_TRUE(style.visible);
    EXPECT_EQ(style.channel, PointChannel::kRcs);
    EXPECT_EQ(style.color, glm::vec3(1.0F));
    EXPECT_FLOAT_EQ(style.size_pixels, 5.0F);
    EXPECT_EQ(style.shape, PointShape::kCircle);
    EXPECT_TRUE(style.ranges.empty());
}

TEST(PointCloudStyleTest, OnlyColormapChannelsUseAValueRange) {
    EXPECT_FALSE(UsesValueRange(PointChannel::kSensorId));
    EXPECT_FALSE(UsesValueRange(PointChannel::kObjectId));
    EXPECT_TRUE(UsesValueRange(PointChannel::kTimeOfFlight));
}

TEST(PointCloudStyleTest, SectionTitlesNameKindAndSensor) {
    EXPECT_EQ(SectionTitle({PointCloudKind::kLidarDetection, 3}), "Lidar detection 3");
    EXPECT_EQ(SectionTitle({PointCloudKind::kRadarDetection, 0}), "Radar detection 0");
    EXPECT_EQ(SectionTitle({PointCloudKind::kLidarReflection, 1}), "Lidar reflection 1");
    EXPECT_EQ(SectionTitle({PointCloudKind::kRadarReflection, 12}), "Radar reflection 12");
}

TEST(PointCloudStyleTest, IdsAreOrderedByKindThenSensorId) {
    EXPECT_LT((PointCloudId {PointCloudKind::kLidarDetection, 9}), (PointCloudId {PointCloudKind::kRadarDetection, 0}));
    EXPECT_LT((PointCloudId {PointCloudKind::kRadarDetection, 9}), (PointCloudId {PointCloudKind::kLidarReflection, 0}));
    EXPECT_LT((PointCloudId {PointCloudKind::kLidarReflection, 1}), (PointCloudId {PointCloudKind::kLidarReflection, 2}));
}

TEST(PointCloudStyleTest, RangeOfAChannelWithoutSettingIsAuto) {
    PointCloudStyle style;
    style.ranges[PointChannel::kIntensity] = RangeSetting {1.0, 2.0};

    EXPECT_EQ(style.RangeOf(PointChannel::kIntensity), (RangeSetting {1.0, 2.0}));
    EXPECT_EQ(style.RangeOf(PointChannel::kReflectivity), RangeSetting {});
}

}  // namespace
}  // namespace vecosim::visualization
