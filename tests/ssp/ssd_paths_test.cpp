// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_paths.h"

#include <gtest/gtest.h>

namespace vecosim::ssp {
namespace {

TEST(SsdPathsTest, RecognizesAbsolutePaths) {
    EXPECT_TRUE(IsAbsolutePath("/opt/a.fmu"));
    EXPECT_TRUE(IsAbsolutePath("C:/a.fmu"));
    EXPECT_TRUE(IsAbsolutePath("c:\\a.fmu"));
    EXPECT_TRUE(IsAbsolutePath("D:"));
    EXPECT_TRUE(IsAbsolutePath("\\\\server\\share\\a.fmu"));
    EXPECT_TRUE(IsAbsolutePath("file:///tmp/a.fmu"));
    EXPECT_TRUE(IsAbsolutePath("FILE:/tmp/a.fmu"));
    EXPECT_FALSE(IsAbsolutePath(""));
    EXPECT_FALSE(IsAbsolutePath("fmus/a.fmu"));
    EXPECT_FALSE(IsAbsolutePath("../a.fmu"));
    EXPECT_FALSE(IsAbsolutePath("C:a.fmu"));
}

TEST(SsdPathsTest, NormalizesLexically) {
    EXPECT_EQ(NormalizePath("fmus/./sub//a.fmu"), "fmus/sub/a.fmu");
    EXPECT_EQ(NormalizePath("fmus/sub/../a.fmu"), "fmus/a.fmu");
    EXPECT_EQ(NormalizePath("../../a.fmu"), "../../a.fmu");
    EXPECT_EQ(NormalizePath("a/../.."), "..");
    EXPECT_EQ(NormalizePath("a/.."), ".");
    EXPECT_EQ(NormalizePath(""), ".");
    EXPECT_EQ(NormalizePath("/../a"), "/a");
    EXPECT_EQ(NormalizePath("/"), "/");
    EXPECT_EQ(NormalizePath("fmus\\sub\\a.fmu"), "fmus/sub/a.fmu");
    EXPECT_EQ(NormalizePath("C:\\x\\..\\y\\a.fmu"), "C:/y/a.fmu");
    EXPECT_EQ(NormalizePath("C:"), "C:/");
    EXPECT_EQ(NormalizePath("\\\\server\\share\\x\\..\\a.fmu"), "//server/share/a.fmu");
    EXPECT_EQ(NormalizePath("//server/share/../a"), "//server/share/a");
}

TEST(SsdPathsTest, ConvertsFileUris) {
    EXPECT_EQ(NormalizePath("file:///tmp/my%20fmus/a.fmu"), "/tmp/my fmus/a.fmu");
    EXPECT_EQ(NormalizePath("file:///C:/Temp/a.fmu"), "C:/Temp/a.fmu");
    EXPECT_EQ(NormalizePath("file://localhost/tmp/a.fmu"), "/tmp/a.fmu");
    EXPECT_EQ(NormalizePath("file://server/share/a.fmu"), "//server/share/a.fmu");
    EXPECT_EQ(NormalizePath("file:/tmp/a%2"), "/tmp/a%2");
    EXPECT_EQ(NormalizePath("file:/tmp/a%00b"), "/tmp/a%00b");
    EXPECT_EQ(NormalizePath("file:///tmp/%2e%2e/a"), "/a");
}

TEST(SsdPathsTest, ResolvesAgainstTheSsdFolder) {
    EXPECT_EQ(ResolvePath("fmus/a.fmu", "/project/systems"), "/project/systems/fmus/a.fmu");
    EXPECT_EQ(ResolvePath("../fmus/a.fmu", "/project/systems"), "/project/fmus/a.fmu");
    EXPECT_EQ(ResolvePath(".", "/project/systems"), "/project/systems");
    EXPECT_EQ(ResolvePath("fmus\\a.fmu", "C:/project"), "C:/project/fmus/a.fmu");
    EXPECT_EQ(ResolvePath("..\\..\\a.fmu", "C:/project/systems"), "C:/a.fmu");
    EXPECT_EQ(ResolvePath("/opt/a.fmu", "/project"), "/opt/a.fmu");
    EXPECT_EQ(ResolvePath("D:\\fmus\\a.fmu", "C:/project"), "D:/fmus/a.fmu");
}

TEST(SsdPathsTest, MakesPathsRelative) {
    EXPECT_EQ(RelativePath("/project/systems/fmus/a.fmu", "/project/systems"), "fmus/a.fmu");
    EXPECT_EQ(RelativePath("/project/fmus/a.fmu", "/project/systems"), "../fmus/a.fmu");
    EXPECT_EQ(RelativePath("/a.fmu", "/project/systems/sub"), "../../../a.fmu");
    EXPECT_EQ(RelativePath("/project/systems", "/project/systems"), ".");
    EXPECT_EQ(RelativePath("/project/systems/x/../a.fmu", "/project/systems/"), "a.fmu");
    EXPECT_EQ(RelativePath("fmus\\a.fmu", "/project"), "fmus/a.fmu");
}

TEST(SsdPathsTest, ComparesDriveLettersWithoutCase) {
    EXPECT_EQ(RelativePath("c:\\project\\fmus\\a.fmu", "C:/project/systems"), "../fmus/a.fmu");
    EXPECT_EQ(RelativePath("//Server/share/a.fmu", "//server/share/systems"), "../a.fmu");
}

TEST(SsdPathsTest, HasNoRelativePathAcrossRoots) {
    EXPECT_FALSE(RelativePath("D:/fmus/a.fmu", "C:/project").has_value());
    EXPECT_FALSE(RelativePath("//server/share/a.fmu", "C:/project").has_value());
    EXPECT_FALSE(RelativePath("//server/other/a.fmu", "//server/share").has_value());
    EXPECT_FALSE(RelativePath("C:/a.fmu", "/project").has_value());
}

TEST(SsdPathsTest, RoundTripsThroughResolveAndRelative) {
    for (const char* stored : {"fmus/a.fmu", "../fmus/a.fmu", "../../x/y/a b.fmu", ".", "sub/../a.fmu"}) {
        const std::string absolute = ResolvePath(stored, "/home/user/project/systems");
        EXPECT_EQ(RelativePath(absolute, "/home/user/project/systems"), NormalizePath(stored)) << stored;
    }
}

TEST(SsdPathsTest, ConvertsToFilesystemPaths) {
    EXPECT_EQ(ToFilesystemPath("fmus/\xC3\xA4.fmu").generic_u8string(), "fmus/\xC3\xA4.fmu");
    const std::string directory = SsdDirectory(std::filesystem::path("relative") / "system.ssd");
    EXPECT_TRUE(IsAbsolutePath(directory));
    EXPECT_EQ(directory.substr(directory.size() - 9), "/relative");
}

TEST(SsdPathsTest, IsInsideFolder) {
    EXPECT_TRUE(IsInsideFolder("/project/systems/fmus/a.fmu", "/project/systems"));
    EXPECT_TRUE(IsInsideFolder("/project/systems", "/project/systems"));
    EXPECT_TRUE(IsInsideFolder("c:/Project/a.fmu", "C:/Project"));
    EXPECT_FALSE(IsInsideFolder("/project/fmus/a.fmu", "/project/systems"));
    EXPECT_FALSE(IsInsideFolder("/project/systems2/a.fmu", "/project/systems"));
    EXPECT_FALSE(IsInsideFolder("D:/fmus/a.fmu", "C:/systems"));
}

}  // namespace
}  // namespace vecosim::ssp
