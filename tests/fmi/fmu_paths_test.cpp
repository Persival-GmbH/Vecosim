// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_paths.h"

#include <filesystem>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::fmi {
namespace {

TEST(SafeEntryPathTest, AcceptsRelativeNames) {
    EXPECT_EQ(SafeEntryPath("modelDescription.xml"), std::filesystem::path("modelDescription.xml"));
    EXPECT_EQ(SafeEntryPath("binaries/linux64/Model.so"), std::filesystem::path("binaries") / "linux64" / "Model.so");
    EXPECT_EQ(SafeEntryPath("resources/"), std::filesystem::path("resources"));
    EXPECT_EQ(SafeEntryPath("./resources//data/./a.txt"), std::filesystem::path("resources") / "data" / "a.txt");
    EXPECT_EQ(SafeEntryPath("resources/file.name.with.dots"), std::filesystem::path("resources") / "file.name.with.dots");
    EXPECT_EQ(SafeEntryPath("resources/.hidden"), std::filesystem::path("resources") / ".hidden");
}

TEST(SafeEntryPathTest, AcceptsUtf8Names) {
    EXPECT_EQ(SafeEntryPath(u8"resources/Stra\u00dfe.txt"), std::filesystem::u8path("resources") / std::filesystem::u8path(u8"Stra\u00dfe.txt"));
}

TEST(SafeEntryPathTest, GivesAnEmptyPathForTheRootFolder) {
    EXPECT_EQ(SafeEntryPath("./"), std::filesystem::path());
    EXPECT_EQ(SafeEntryPath("."), std::filesystem::path());
}

TEST(SafeEntryPathTest, RejectsParentFolders) {
    EXPECT_FALSE(SafeEntryPath(".."));
    EXPECT_FALSE(SafeEntryPath("../evil"));
    EXPECT_FALSE(SafeEntryPath("resources/../../evil"));
    EXPECT_FALSE(SafeEntryPath("resources/.."));
    // Windows shortens trailing dots and spaces, so these could become "..".
    EXPECT_FALSE(SafeEntryPath("resources/.../evil"));
    EXPECT_FALSE(SafeEntryPath("resources/.. /evil"));
}

TEST(SafeEntryPathTest, RejectsAbsolutePathsAndDriveLetters) {
    EXPECT_FALSE(SafeEntryPath("/etc/passwd"));
    EXPECT_FALSE(SafeEntryPath("C:/Windows/evil.dll"));
    EXPECT_FALSE(SafeEntryPath("C:evil.dll"));
    EXPECT_FALSE(SafeEntryPath("\\\\server\\share\\evil"));
    EXPECT_FALSE(SafeEntryPath("resources/file.txt:stream"));
}

TEST(SafeEntryPathTest, RejectsBackslashesAndControlCharacters) {
    EXPECT_FALSE(SafeEntryPath("..\\evil"));
    EXPECT_FALSE(SafeEntryPath("resources\\a.txt"));
    EXPECT_FALSE(SafeEntryPath(std::string("resources/a\0b", 13)));
    EXPECT_FALSE(SafeEntryPath("resources/a\nb"));
}

TEST(SafeEntryPathTest, RejectsWindowsDeviceNames) {
    EXPECT_FALSE(SafeEntryPath("resources/CON"));
    EXPECT_FALSE(SafeEntryPath("resources/nul.txt"));
    EXPECT_FALSE(SafeEntryPath("com1"));
    EXPECT_FALSE(SafeEntryPath("LPT9.log"));
    EXPECT_FALSE(SafeEntryPath("resources/NUL .txt"));
    EXPECT_FALSE(SafeEntryPath("resources/CONIN$"));
    EXPECT_FALSE(SafeEntryPath("resources/conout$.log"));
    EXPECT_TRUE(SafeEntryPath("resources/CONFIG.txt"));
    EXPECT_TRUE(SafeEntryPath("resources/COM.txt"));
}

TEST(SafeEntryPathTest, RejectsNamesThatWindowsShortens) {
    EXPECT_FALSE(SafeEntryPath("resources/a."));
    EXPECT_FALSE(SafeEntryPath("resources/a "));
    EXPECT_FALSE(SafeEntryPath("resources /a.txt"));
}

TEST(SafeEntryPathTest, RejectsEmptyNames) { EXPECT_FALSE(SafeEntryPath("")); }

TEST(ModelIdentifierTest, AcceptsNamesThatAreSafeAsFileNames) {
    EXPECT_TRUE(IsSafeModelIdentifier("OSMPDummySensor"));
    EXPECT_TRUE(IsSafeModelIdentifier("_model_2"));
    // Not C identifiers as FMI 2.0 asks, but used by existing FMUs.
    EXPECT_TRUE(IsSafeModelIdentifier("osmp-network-proxy"));
    EXPECT_TRUE(IsSafeModelIdentifier("sl-1-0-sensor-model-repository-template"));
    EXPECT_TRUE(IsSafeModelIdentifier("model.v2"));
}

TEST(ModelIdentifierTest, RejectsPathsAndOtherUnsafeNames) {
    EXPECT_FALSE(IsSafeModelIdentifier(""));
    EXPECT_FALSE(IsSafeModelIdentifier(".."));
    EXPECT_FALSE(IsSafeModelIdentifier("../model"));
    EXPECT_FALSE(IsSafeModelIdentifier("lib/model"));
    EXPECT_FALSE(IsSafeModelIdentifier("lib\\model"));
    EXPECT_FALSE(IsSafeModelIdentifier("C:model"));
    EXPECT_FALSE(IsSafeModelIdentifier("my model"));
    EXPECT_FALSE(IsSafeModelIdentifier("NUL"));
}

TEST(BinaryPathTest, FollowsTheFmi2Layout) {
    EXPECT_EQ(BinaryRelativePath(Platform::kLinux64, "OSMPDummySensor"), std::filesystem::path("binaries") / "linux64" / "OSMPDummySensor.so");
    EXPECT_EQ(BinaryRelativePath(Platform::kWin64, "OSMPDummySensor"), std::filesystem::path("binaries") / "win64" / "OSMPDummySensor.dll");
    EXPECT_EQ(PlatformFolder(Platform::kLinux64), "linux64");
    EXPECT_EQ(PlatformFolder(Platform::kWin64), "win64");
}

TEST(BinaryPathTest, CurrentPlatformMatchesTheBuild) {
#ifdef _WIN32
    EXPECT_EQ(CurrentPlatform(), Platform::kWin64);
#else
    EXPECT_EQ(CurrentPlatform(), Platform::kLinux64);
#endif
}

TEST(FileUriTest, EncodesPosixPaths) {
    EXPECT_EQ(FileUri("/tmp/fmu/resources"), "file:///tmp/fmu/resources");
    EXPECT_EQ(FileUri("/tmp/my fmu/res%ources"), "file:///tmp/my%20fmu/res%25ources");
    EXPECT_EQ(FileUri(std::filesystem::u8path(u8"/tmp/Stra\u00dfe")), "file:///tmp/Stra%C3%9Fe");
}

TEST(FileUriTest, PutsTheDriveLetterIntoThePath) {
    // A path with a drive letter, as on Windows; on Linux it is a relative path of the same text.
    EXPECT_EQ(FileUri("C:/Temp/fmu/resources"), "file:///C:/Temp/fmu/resources");
}

}  // namespace
}  // namespace vecosim::fmi
