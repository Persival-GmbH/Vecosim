// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/trace_source.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>
#include <zstd.h>

#include "osi/trace_reader.h"
#include "support/mcap_file_writer.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::engine {

namespace {

std::filesystem::path Fixture(const std::string& name) { return std::filesystem::path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "mcap" / name; }

template <typename Message>
std::vector<std::uint64_t> HostVehicles(TraceSource& source) {
    std::vector<std::uint64_t> ids;
    while (std::optional<std::string> data = source.Next()) {
        Message message;
        EXPECT_TRUE(message.ParseFromString(*data));
        ids.push_back(message.host_vehicle_id().value());
    }
    return ids;
}

std::string SensorView(const std::uint64_t host_vehicle) {
    osi3::SensorView view;
    view.mutable_version()->set_version_major(3);
    view.mutable_version()->set_version_minor(9);
    view.mutable_host_vehicle_id()->set_value(host_vehicle);
    return view.SerializeAsString();
}

std::string ExpectError(const std::filesystem::path& path, const std::string& channel = "") {
    try {
        OpenTraceSource(path, channel);
    } catch (const osi::TraceError& error) {
        return error.what();
    }
    ADD_FAILURE() << "no error for " << path;
    return {};
}

}  // namespace

TEST(TraceSourceTest, ABinaryTraceTakesItsTypeFromItsNameAndItsVersionFromItsFirstMessage) {
    const test::TempDirectory temp;
    const std::filesystem::path path = temp.Path() / "20260101T120000Z_sv_380_32112_3_esmini.osi";
    test::WriteTraceFile(path, {SensorView(1), SensorView(2), SensorView(3)});
    const std::unique_ptr<TraceSource> source = OpenTraceSource(path, "");
    EXPECT_EQ(source->MessageType(), osi::OsiMessageType::kSensorView);
    EXPECT_EQ(source->OsiVersion(), "3.9.0");
    EXPECT_EQ(source->Description(), path.u8string());
    EXPECT_EQ(HostVehicles<osi3::SensorView>(*source), (std::vector<std::uint64_t> {1, 2, 3}));
    EXPECT_FALSE(source->Next());
}

TEST(TraceSourceTest, ABinaryTraceWithoutTheTypeInItsNameCannotBePlayed) {
    const test::TempDirectory temp;
    const std::filesystem::path path = temp.Path() / "recording.osi";
    test::WriteTraceFile(path, {SensorView(1)});
    EXPECT_NE(ExpectError(path).find("naming convention"), std::string::npos);
}

TEST(TraceSourceTest, ABinaryTraceHasNoChannels) {
    const test::TempDirectory temp;
    const std::filesystem::path path = temp.Path() / "20260101T120000Z_sv_380_32112_1_x.osi";
    test::WriteTraceFile(path, {SensorView(1)});
    EXPECT_NE(ExpectError(path, "sv").find("single channel"), std::string::npos);
}

TEST(TraceSourceTest, OtherFormatsCannotBePlayed) {
    EXPECT_NE(ExpectError("trace.txth").find("plain-text"), std::string::npos);
    EXPECT_NE(ExpectError("scenario.xosc").find("no OSI trace file"), std::string::npos);
    EXPECT_FALSE(ExpectError("missing/20260101T120000Z_sv_380_32112_1_x.osi").empty());
    EXPECT_FALSE(ExpectError("missing/trace.mcap").empty());
}

TEST(TraceSourceTest, AnMcapTraceIsPlayedFromItsOnlyOsiChannel) {
    for (const char* name : {"sv_none.mcap", "sv_lz4.mcap"}) {
        const std::unique_ptr<TraceSource> source = OpenTraceSource(Fixture(name), "");
        EXPECT_EQ(source->MessageType(), osi::OsiMessageType::kSensorView) << name;
        EXPECT_EQ(source->OsiVersion(), "3.8.0");
        EXPECT_NE(source->Description().find("\"Esmini.OSMPSensorViewOut\""), std::string::npos);
        EXPECT_EQ(HostVehicles<osi3::SensorView>(*source), (std::vector<std::uint64_t> {1, 2, 3, 4, 5})) << name;
    }
}

TEST(TraceSourceTest, AChannelOfAnMcapTraceWithSeveralIsChosenByItsTopic) {
    EXPECT_NE(ExpectError(Fixture("sv_gt_zstd.mcap")).find("2 OSI channels"), std::string::npos);
    const std::unique_ptr<TraceSource> views = OpenTraceSource(Fixture("sv_gt_zstd.mcap"), "Esmini.OSMPSensorViewOut");
    EXPECT_EQ(HostVehicles<osi3::SensorView>(*views), (std::vector<std::uint64_t> {1, 2, 3, 4, 5}));
    const std::unique_ptr<TraceSource> truths = OpenTraceSource(Fixture("sv_gt_zstd.mcap"), "Esmini.OSMPGroundTruth");
    EXPECT_EQ(truths->MessageType(), osi::OsiMessageType::kGroundTruth);
    EXPECT_EQ(HostVehicles<osi3::GroundTruth>(*truths), (std::vector<std::uint64_t> {100, 102}));
    const std::string error = ExpectError(Fixture("sv_gt_zstd.mcap"), "Esmini.Other");
    EXPECT_NE(error.find("sv_gt_zstd.mcap"), std::string::npos) << error;
    EXPECT_NE(error.find("no OSI channel \"Esmini.Other\""), std::string::npos) << error;
}

TEST(TraceSourceTest, ManyZstdChunksAreRead) {
    const test::TempDirectory temp;
    test::McapTestFile file;
    file.channels.push_back(test::OsiTestChannel(1, "sv", "SensorView"));
    for (std::uint64_t chunk = 0; chunk < 4; ++chunk) {
        file.chunks.push_back({{1, chunk, SensorView((2 * chunk) + 1)}, {1, chunk, SensorView((2 * chunk) + 2)}});
    }
    file.compression = "zstd";
    file.compress = [](const std::string_view records) {
        std::string compressed(ZSTD_compressBound(records.size()), '\0');
        compressed.resize(ZSTD_compress(compressed.data(), compressed.size(), records.data(), records.size(), 1));
        return compressed;
    };
    const std::filesystem::path path = temp.Path() / "chunks.mcap";
    test::WriteMcapFile(path, file);
    const std::unique_ptr<TraceSource> source = OpenTraceSource(path, "");
    EXPECT_EQ(HostVehicles<osi3::SensorView>(*source), (std::vector<std::uint64_t> {1, 2, 3, 4, 5, 6, 7, 8}));
}

}  // namespace vecosim::engine
