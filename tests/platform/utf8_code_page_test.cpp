// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Vecosim's executables and tests run with UTF-8 as their ANSI code page on Windows (packaging/windows/utf8.manifest),
// so that narrow strings and file names are UTF-8 there as on Linux, also inside the FMUs they load.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "support/temp_directory.h"

namespace vecosim {
namespace {

TEST(Utf8CodePageTest, TheProcessCodePageIsUtf8) {
#ifdef _WIN32
    EXPECT_EQ(GetACP(), static_cast<UINT>(CP_UTF8)) << "the manifest packaging/windows/utf8.manifest is not embedded";
#else
    GTEST_SKIP() << "Linux has no ANSI code page; narrow strings are UTF-8 anyway.";
#endif
}

// What FMUs do: open a file with a UTF-8 file name through the C library's narrow function.
TEST(Utf8CodePageTest, NarrowFileFunctionsTakeUtf8Names) {
    const test::TempDirectory temp;
    const std::filesystem::path folder = temp.Path() / std::filesystem::u8path("Prüfstand ä €");
    std::filesystem::create_directories(folder);
    const std::filesystem::path file = folder / "y.txt";
    std::ofstream(file) << "a";

    std::FILE* stream = std::fopen(file.u8string().c_str(), "rb");
    ASSERT_NE(stream, nullptr) << file.u8string();
    EXPECT_EQ(std::fgetc(stream), 'a');
    static_cast<void>(std::fclose(stream));
}

}  // namespace
}  // namespace vecosim
