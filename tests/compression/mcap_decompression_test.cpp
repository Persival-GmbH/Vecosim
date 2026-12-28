// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "compression/mcap_decompression.h"

#include <cstddef>
#include <string>
#include <string_view>

#include <gtest/gtest.h>
#include <lz4frame.h>
#include <zstd.h>

#include "osi/trace_reader.h"

namespace vecosim::compression {

namespace {

// Records that compress well, larger than one LZ4 block.
std::string Records() {
    std::string records;
    for (int i = 0; i < 20000; ++i) {
        records += "record " + std::to_string(i % 97) + ";";
    }
    return records;
}

std::string Zstd(const std::string_view data) {
    std::string compressed(ZSTD_compressBound(data.size()), '\0');
    const std::size_t size = ZSTD_compress(compressed.data(), compressed.size(), data.data(), data.size(), 3);
    EXPECT_EQ(ZSTD_isError(size), 0U);
    compressed.resize(size);
    return compressed;
}

std::string Lz4(const std::string_view data) {
    std::string compressed(LZ4F_compressFrameBound(data.size(), nullptr), '\0');
    const std::size_t size = LZ4F_compressFrame(compressed.data(), compressed.size(), data.data(), data.size(), nullptr);
    EXPECT_EQ(LZ4F_isError(size), 0U);
    compressed.resize(size);
    return compressed;
}

}  // namespace

TEST(McapDecompressionTest, DecompressesZstd) {
    const std::string records = Records();
    EXPECT_EQ(DecompressMcapChunk("zstd", Zstd(records), records.size()), records);
}

TEST(McapDecompressionTest, DecompressesLz4Frames) {
    const std::string records = Records();
    EXPECT_EQ(DecompressMcapChunk("lz4", Lz4(records), records.size()), records);
}

TEST(McapDecompressionTest, EmptyRecordsStayEmpty) {
    EXPECT_EQ(DecompressMcapChunk("zstd", Zstd(""), 0), "");
    EXPECT_EQ(DecompressMcapChunk("lz4", Lz4(""), 0), "");
}

TEST(McapDecompressionTest, AWrongUncompressedSizeIsAnError) {
    const std::string records = Records();
    EXPECT_THROW(DecompressMcapChunk("zstd", Zstd(records), records.size() + 1), osi::TraceError);
    EXPECT_THROW(DecompressMcapChunk("zstd", Zstd(records), records.size() - 1), osi::TraceError);
    EXPECT_THROW(DecompressMcapChunk("lz4", Lz4(records), records.size() + 1), osi::TraceError);
    EXPECT_THROW(DecompressMcapChunk("lz4", Lz4(records), records.size() - 1), osi::TraceError);
}

TEST(McapDecompressionTest, DamagedDataIsAnError) {
    const std::string records = Records();
    EXPECT_THROW(DecompressMcapChunk("zstd", "not zstd", records.size()), osi::TraceError);
    EXPECT_THROW(DecompressMcapChunk("lz4", "not lz4", records.size()), osi::TraceError);
    const std::string lz4 = Lz4(records);
    EXPECT_THROW(DecompressMcapChunk("lz4", lz4.substr(0, lz4.size() / 2), records.size()), osi::TraceError);
}

TEST(McapDecompressionTest, AnImplausibleUncompressedSizeIsAnErrorBeforeAllocating) {
    const std::string records = Records();
    constexpr std::uint64_t kHundredGigabytes = std::uint64_t {100} << 30U;
    EXPECT_THROW(DecompressMcapChunk("zstd", Zstd(records), kHundredGigabytes), osi::TraceError);
    EXPECT_THROW(DecompressMcapChunk("lz4", Lz4(records), kHundredGigabytes), osi::TraceError);
}

TEST(McapDecompressionTest, OtherCompressionsAreAnError) {
    try {
        DecompressMcapChunk("bz2", "data", 4);
        FAIL() << "no error";
    } catch (const osi::TraceError& error) {
        EXPECT_NE(std::string(error.what()).find("\"bz2\""), std::string::npos);
    }
}

}  // namespace vecosim::compression
