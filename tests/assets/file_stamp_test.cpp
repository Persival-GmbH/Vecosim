// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/file_stamp.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

TEST(FileStampTest, MissingFileHasAnEmptyStamp) {
    const test::TempDirectory directory;

    const FileStamp stamp = ReadFileStamp(directory.Path() / "missing.gltf");

    EXPECT_FALSE(stamp.exists);
    EXPECT_EQ(stamp, FileStamp {});
}

TEST(FileStampTest, FolderCountsAsMissing) {
    const test::TempDirectory directory;

    EXPECT_FALSE(ReadFileStamp(directory.Path()).exists);
}

TEST(FileStampTest, ExistingFileHasItsSize) {
    const test::TempDirectory directory;
    const auto file = test::WriteTextFile(directory.Path() / "model.gltf", "12345");

    const FileStamp stamp = ReadFileStamp(file);

    EXPECT_TRUE(stamp.exists);
    EXPECT_EQ(stamp.size, 5U);
    EXPECT_EQ(ReadFileStamp(file), stamp) << "reading again gives the same stamp";
}

TEST(FileStampTest, RewrittenFileWithAnotherSizeChangesTheStamp) {
    const test::TempDirectory directory;
    const auto file = test::WriteTextFile(directory.Path() / "model.gltf", "12345");
    const FileStamp before = ReadFileStamp(file);

    test::WriteTextFile(file, "123456");

    EXPECT_NE(ReadFileStamp(file), before);
}

TEST(FileStampTest, NewModificationTimeChangesTheStamp) {
    const test::TempDirectory directory;
    const auto file = test::WriteTextFile(directory.Path() / "model.gltf", "12345");
    const FileStamp before = ReadFileStamp(file);

    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(10));

    const FileStamp after = ReadFileStamp(file);
    EXPECT_EQ(after.size, before.size);
    EXPECT_NE(after, before);
}

TEST(FileStampTest, StampedFilesAreUnchangedUntilOneOfThemChanges) {
    std::map<std::string, FileStamp> stamps {{"a", {true, 1, 10}}, {"b", {true, 2, 20}}};
    const FileStampReader reader = [&stamps](const std::filesystem::path& file) { return stamps[file.u8string()]; };

    const auto stamped = StampFiles({"a", "b"}, reader);

    ASSERT_EQ(stamped.size(), 2U);
    EXPECT_EQ(stamped[0].file, std::filesystem::path("a"));
    EXPECT_EQ(stamped[1].stamp, (FileStamp {true, 2, 20}));
    EXPECT_TRUE(FilesUnchanged(stamped, reader));
    stamps["b"].modified = 21;
    EXPECT_FALSE(FilesUnchanged(stamped, reader));
    stamps["b"].modified = 20;
    stamps["a"] = FileStamp {};  // deleted
    EXPECT_FALSE(FilesUnchanged(stamped, reader));
}

TEST(FileStampTest, NoFilesAreAlwaysUnchanged) {
    const FileStampReader reader = [](const std::filesystem::path& /*file*/) { return FileStamp {}; };

    EXPECT_TRUE(FilesUnchanged({}, reader));
}

}  // namespace
}  // namespace vecosim::assets
