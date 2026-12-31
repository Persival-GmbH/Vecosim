// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_file_name.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::osi {
namespace {

TEST(TraceFileNameTest, DetectsTypesFromNamingConvention) {
    EXPECT_EQ(MessageTypeFromTraceFileName("20250501T084511Z_gt_380_2112_84_example.osi"), OsiMessageType::kGroundTruth);
    EXPECT_EQ(MessageTypeFromTraceFileName("/data/20250501T084511Z_sv_380_2112_84_example.osi"), OsiMessageType::kSensorView);
    EXPECT_EQ(MessageTypeFromTraceFileName("20250501T084511Z_sd_380_2112_84_example.osi"), OsiMessageType::kSensorData);
}

TEST(TraceFileNameTest, DetectsAllMessageTypes) {
    for (const OsiMessageType type : kAllOsiMessageTypes) {
        const std::string name = "20261113T101500Z_" + std::string(ShortName(type)) + "_380_32112_7_x.osi";
        EXPECT_EQ(MessageTypeFromTraceFileName(name), type) << name;
    }
}

TEST(TraceFileNameTest, DetectsTheTypeOfIncompleteTraces) {
    EXPECT_EQ(MessageTypeFromTraceFileName("20261113T101500Z_sd_380_32112_incomplete_writer.osi"), OsiMessageType::kSensorData);
}

TEST(TraceFileNameTest, RejectsNamesWithoutType) {
    EXPECT_FALSE(MessageTypeFromTraceFileName("recording.osi"));
    EXPECT_FALSE(MessageTypeFromTraceFileName("20250501T084511Z_xx_380.osi"));
    EXPECT_FALSE(MessageTypeFromTraceFileName(""));
}

TEST(TraceFileNameTest, OnlyUsesTheTypePosition) { EXPECT_FALSE(MessageTypeFromTraceFileName("sd_20250501T084511Z_380.osi")); }

TEST(TraceFileNameTest, FormatsTheNamingConvention) {
    TraceFileNameParts parts {"20261113T101500Z", OsiMessageType::kSensorView, "3.8.0", "3.21.12", 100, "writer_camera"};
    EXPECT_EQ(FormatTraceFileName(parts), "20261113T101500Z_sv_380_32112_100_writer_camera.osi");

    parts.frames.reset();
    EXPECT_EQ(FormatTraceFileName(parts), "20261113T101500Z_sv_380_32112_incomplete_writer_camera.osi");
    EXPECT_EQ(MessageTypeFromTraceFileName(FormatTraceFileName(parts)), OsiMessageType::kSensorView);
}

TEST(TraceFileNameTest, FormatsUnknownVersionsAndEmptyCustomParts) {
    const TraceFileNameParts parts {"20261113T101500Z", OsiMessageType::kTrafficUpdate, "", "3.21.12", 0, ""};
    EXPECT_EQ(FormatTraceFileName(parts), "20261113T101500Z_tu_0_32112_0.osi");
}

TEST(TraceFileNameTest, FormatsMultiChannelTraceNamesWithTheMcapExtension) {
    TraceFileNameParts parts {"20261113T101500Z", OsiMessageType::kSensorView, "3.8.0", "3.21.12", 5, "writer", TraceFileFormat::kMcap};
    EXPECT_EQ(FormatTraceFileName(parts), "20261113T101500Z_sv_380_32112_5_writer.mcap");
    parts.frames.reset();
    EXPECT_EQ(FormatTraceFileName(parts), "20261113T101500Z_sv_380_32112_incomplete_writer.mcap");
    EXPECT_EQ(MessageTypeFromTraceFileName(FormatTraceFileName(parts)), OsiMessageType::kSensorView);
}

TEST(TraceFileNameTest, ParsingGivesTheFormatOfTheExtension) {
    const auto binary = ParseTraceFileName("20261113T101500Z_sd_380_32112_42_x.osi");
    ASSERT_TRUE(binary);
    EXPECT_EQ(binary->format, TraceFileFormat::kBinary);
    const auto mcap = ParseTraceFileName("20261113T101500Z_sd_380_32112_42_x.mcap");
    ASSERT_TRUE(mcap);
    EXPECT_EQ(mcap->format, TraceFileFormat::kMcap);
    EXPECT_EQ(mcap->custom, "x");
    EXPECT_EQ(mcap->frames, 42U);
}

TEST(TraceFileNameTest, FormatNamesAreThoseOfTheSystemFile) {
    EXPECT_EQ(ToString(TraceFileFormat::kBinary), "osi");
    EXPECT_EQ(ToString(TraceFileFormat::kMcap), "mcap");
    EXPECT_EQ(TraceFileFormatFromName("osi"), TraceFileFormat::kBinary);
    EXPECT_EQ(TraceFileFormatFromName("mcap"), TraceFileFormat::kMcap);
    EXPECT_FALSE(TraceFileFormatFromName("MCAP"));
    EXPECT_FALSE(TraceFileFormatFromName(""));
    EXPECT_EQ(TraceFileExtension(TraceFileFormat::kBinary), ".osi");
    EXPECT_EQ(TraceFileExtension(TraceFileFormat::kMcap), ".mcap");
}

TEST(TraceFileNameTest, ParsesNamesOfTheConvention) {
    const auto parts = ParseTraceFileName("20261113T101500Z_sd_380_32112_42_writer_camera.osi");
    ASSERT_TRUE(parts);
    EXPECT_EQ(parts->timestamp, "20261113T101500Z");
    EXPECT_EQ(parts->type, OsiMessageType::kSensorData);
    EXPECT_EQ(parts->osi_version, "380");
    EXPECT_EQ(parts->protobuf_version, "32112");
    EXPECT_EQ(parts->frames, 42U);
    EXPECT_EQ(parts->custom, "writer_camera");

    const auto incomplete = ParseTraceFileName("20261113T101500Z_tu_380_32112_incomplete.osi");
    ASSERT_TRUE(incomplete);
    EXPECT_FALSE(incomplete->frames);
    EXPECT_EQ(incomplete->custom, "");
}

TEST(TraceFileNameTest, ParsingRejectsNamesOutsideTheConvention) {
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_sd_380_32112_42_x.txth"));
    EXPECT_FALSE(ParseTraceFileName("2026-11-13_sd_380_32112_42_x.osi"));
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_xx_380_32112_42_x.osi"));
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_sd_3.8_32112_42_x.osi"));
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_sd_380_32112_some_x.osi"));
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_sd_380_32112_99999999999999999999999_x.osi"));
    EXPECT_FALSE(ParseTraceFileName("20261113T101500Z_sd_380.osi"));
}

TEST(TraceFileNameTest, SanitizesTheCustomPart) {
    EXPECT_EQ(SanitizeTraceNamePart("a/b\\c d:e.f_g-h"), "a-b-c-d-e.f_g-h");
    EXPECT_EQ(SanitizeTraceNamePart("\xC3\xA4"), "--");
}

TEST(TraceFileNameTest, KeepsTheDigitsOfVersions) {
    EXPECT_EQ(VersionDigits("3.8.0"), "380");
    EXPECT_EQ(VersionDigits("3.21.12"), "32112");
    EXPECT_EQ(VersionDigits("none"), "0");
}

TEST(TraceFileNameTest, FormatsTimestampsInUtc) {
    // 2026-11-13T10:15:00Z
    constexpr std::int64_t kSecondsSinceEpoch = 1794564900;
    const std::chrono::system_clock::time_point time {std::chrono::seconds(kSecondsSinceEpoch)};
    EXPECT_EQ(FormatTraceTimestamp(time), "20261113T101500Z");
}

TEST(TraceFileNameTest, KnowsTheProtobufVersion) {
    const std::string version = ProtobufVersion();
    EXPECT_EQ(std::count(version.begin(), version.end(), '.'), 2) << version;
}

TEST(OsiMessageTypeTest, MapsNamesAndAbbreviations) {
    for (const OsiMessageType type : kAllOsiMessageTypes) {
        EXPECT_EQ(MessageTypeFromName(ToString(type)), type);
        EXPECT_EQ(MessageTypeFromShortName(ShortName(type)), type);
    }
    EXPECT_FALSE(MessageTypeFromName("sensorview"));
    EXPECT_FALSE(MessageTypeFromShortName("xx"));
    EXPECT_EQ(ShortName(OsiMessageType::kTrafficCommandUpdate), "tcu");
    EXPECT_EQ(ShortName(OsiMessageType::kHostVehicleData), "hvd");
}

TEST(OsiMessageTypeTest, OnlyGroundTruthSensorViewAndSensorDataAreDisplayable) {
    EXPECT_TRUE(IsDisplayable(OsiMessageType::kGroundTruth));
    EXPECT_TRUE(IsDisplayable(OsiMessageType::kSensorView));
    EXPECT_TRUE(IsDisplayable(OsiMessageType::kSensorData));
    EXPECT_FALSE(IsDisplayable(OsiMessageType::kTrafficUpdate));
    EXPECT_FALSE(IsDisplayable(OsiMessageType::kSensorViewConfiguration));
}

TEST(OsiMessageTypeTest, HasMessageNames) {
    EXPECT_EQ(ToString(OsiMessageType::kGroundTruth), "GroundTruth");
    EXPECT_EQ(ToString(OsiMessageType::kSensorView), "SensorView");
    EXPECT_EQ(ToString(OsiMessageType::kSensorData), "SensorData");
}

}  // namespace
}  // namespace vecosim::osi
