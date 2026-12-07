// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_writer.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"
#include "support/temp_directory.h"

namespace vecosim::osi {
namespace {

std::string SensorViewAt(const std::int64_t seconds) {
    osi3::SensorView view;
    view.mutable_timestamp()->set_seconds(seconds);
    return view.SerializeAsString();
}

TraceFileNameParts Parts() { return TraceFileNameParts {"20261113T101500Z", OsiMessageType::kSensorView, "3.8.0", "3.21.12", std::nullopt, "writer"}; }

std::string ReadText(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::vector<std::filesystem::path> FilesIn(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        files.push_back(entry.path());
    }
    return files;
}

TEST(TraceWriterTest, EncodesTheFrameLengthLittleEndian) {
    const auto bytes = EncodeTraceFrameLength(0x01020304U);
    EXPECT_EQ(bytes[0], 0x04);
    EXPECT_EQ(bytes[1], 0x03);
    EXPECT_EQ(bytes[2], 0x02);
    EXPECT_EQ(bytes[3], 0x01);
}

TEST(TraceWriterTest, WritesAnIncompleteFileAndRenamesItOnClose) {
    const test::TempDirectory directory;
    const auto folder = directory.Path() / "out";
    TraceWriter writer(folder, Parts());
    EXPECT_EQ(writer.Path().filename(), "20261113T101500Z_sv_380_32112_incomplete_writer.osi");
    for (std::int64_t second = 1; second <= 3; ++second) {
        const std::string message = SensorViewAt(second);
        writer.Write(message.data(), message.size());
    }
    writer.Flush();

    const auto final_path = writer.Close();

    EXPECT_EQ(final_path.filename(), "20261113T101500Z_sv_380_32112_3_writer.osi");
    EXPECT_EQ(writer.FrameCount(), 3U);
    EXPECT_FALSE(writer.IsOpen());
    ASSERT_EQ(FilesIn(folder).size(), 1U);
    TraceReader reader(final_path, *MessageTypeFromTraceFileName(final_path));
    ASSERT_EQ(reader.FrameCount(), 3U);
    EXPECT_EQ(reader.ReadFrame(2).sensor_view(0).timestamp().seconds(), 3);
}

TEST(TraceWriterTest, AFlushedIncompleteFileIsReadable) {
    const test::TempDirectory directory;
    auto writer = std::make_unique<TraceWriter>(directory.Path(), Parts());
    const std::string message = SensorViewAt(1);
    writer->Write(message.data(), message.size());
    writer->Flush();

    // As after a crash: the file is read while still open under its incomplete name.
    const auto path = writer->Path();
    ASSERT_EQ(MessageTypeFromTraceFileName(path), OsiMessageType::kSensorView);
    const TraceReader reader(path, OsiMessageType::kSensorView);
    EXPECT_EQ(reader.FrameCount(), 1U);
    EXPECT_FALSE(reader.HasTruncatedTail());
}

TEST(TraceWriterTest, ClosesOnDestruction) {
    const test::TempDirectory directory;
    { const TraceWriter writer(directory.Path(), Parts()); }
    const auto files = FilesIn(directory.Path());
    ASSERT_EQ(files.size(), 1U);
    EXPECT_EQ(files.front().filename(), "20261113T101500Z_sv_380_32112_0_writer.osi");
}

TEST(TraceWriterTest, KeepsRecordingsOfEarlierRuns) {
    // Earlier runs have another timestamp, so their files stay, complete or incomplete.
    const test::TempDirectory directory;
    std::ofstream(directory.Path() / "20250101T000000Z_sv_380_32112_9_writer.osi") << "x";
    std::ofstream(directory.Path() / "20250101T000000Z_sv_380_32112_incomplete_writer.osi") << "x";

    TraceWriter writer(directory.Path(), Parts());
    writer.Close();

    EXPECT_EQ(FilesIn(directory.Path()).size(), 3U);
}

TEST(TraceWriterTest, ReplacesOnlyAFileWithExactlyTheSameName) {
    const test::TempDirectory directory;
    std::ofstream(directory.Path() / "20261113T101500Z_sv_380_32112_incomplete_writer.osi") << "stale";
    std::ofstream(directory.Path() / "20261113T101500Z_sv_380_32112_0_writer.osi") << "earlier";
    std::ofstream(directory.Path() / "20261113T101500Z_sv_380_32112_7_writer.osi") << "other frame count";

    TraceWriter writer(directory.Path(), Parts());
    writer.Close();

    const auto files = FilesIn(directory.Path());
    ASSERT_EQ(files.size(), 2U);
    EXPECT_EQ(ReadText(directory.Path() / "20261113T101500Z_sv_380_32112_0_writer.osi"), "") << "replaced by the empty recording";
    EXPECT_EQ(ReadText(directory.Path() / "20261113T101500Z_sv_380_32112_7_writer.osi"), "other frame count");
}

TEST(TraceWriterTest, KeepsRecordingsOfOtherNames) {
    const test::TempDirectory directory;
    std::ofstream(directory.Path() / "20261113T101500Z_sv_380_32112_5_writer_2.osi") << "x";
    std::ofstream(directory.Path() / "20261113T101500Z_sv_380_32112_abc_writer.osi") << "x";

    TraceWriter writer(directory.Path(), Parts());
    writer.Close();

    EXPECT_EQ(FilesIn(directory.Path()).size(), 3U);
}

TEST(TraceWriterTest, RejectsWritesAfterClose) {
    const test::TempDirectory directory;
    TraceWriter writer(directory.Path(), Parts());
    writer.Close();
    EXPECT_NO_THROW(writer.Close());
    const std::string message = SensorViewAt(1);
    EXPECT_THROW(writer.Write(message.data(), message.size()), TraceError);
    EXPECT_THROW(writer.Write(nullptr, 1), TraceError);
}

TEST(TraceWriterTest, ReportsAFolderThatCannotBeCreated) {
    const test::TempDirectory directory;
    std::ofstream(directory.Path() / "file") << "x";
    EXPECT_THROW(TraceWriter(directory.Path() / "file" / "sub", Parts()), TraceError);
}

}  // namespace
}  // namespace vecosim::osi
