// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "compression/mcap_decompression.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>

#include <lz4frame.h>
#include <zstd.h>

#include "osi/trace_reader.h"

namespace vecosim::compression {

namespace {

/// The largest chunk that is decompressed. The uncompressed size is read from the file, so without a limit a small
/// damaged or crafted chunk could make the process allocate and fill gigabytes before decompression fails.
constexpr std::uint64_t kMaxUncompressedChunkSize = std::uint64_t {2} << 30U;

std::string Allocate(const std::uint64_t size) {
    if (size > kMaxUncompressedChunkSize) {
        throw osi::TraceError("An MCAP chunk states an uncompressed size of " + std::to_string(size) + " bytes, more than the " + std::to_string(kMaxUncompressedChunkSize) +
                              " bytes Vecosim decompresses.");
    }
    std::string buffer;
    try {
        buffer.resize(static_cast<std::size_t>(size));
    } catch (const std::bad_alloc&) {
        throw osi::TraceError("An MCAP chunk is too large to decompress (" + std::to_string(size) + " bytes).");
    } catch (const std::length_error&) {
        throw osi::TraceError("An MCAP chunk is too large to decompress (" + std::to_string(size) + " bytes).");
    }
    return buffer;
}

std::string DecompressZstd(const std::string_view compressed, const std::uint64_t uncompressed_size) {
    std::string records = Allocate(uncompressed_size);
    const std::size_t result = ZSTD_decompress(records.data(), records.size(), compressed.data(), compressed.size());
    if (ZSTD_isError(result) != 0U) {
        throw osi::TraceError(std::string("An MCAP chunk cannot be decompressed with zstd: ") + ZSTD_getErrorName(result) + ".");
    }
    if (result != records.size()) {
        throw osi::TraceError("An MCAP chunk decompresses to " + std::to_string(result) + " bytes instead of the stated " + std::to_string(uncompressed_size) + ".");
    }
    return records;
}

struct Lz4ContextDeleter {
    void operator()(LZ4F_dctx* context) const { LZ4F_freeDecompressionContext(context); }
};

std::string DecompressLz4(const std::string_view compressed, const std::uint64_t uncompressed_size) {
    LZ4F_dctx* raw_context = nullptr;
    if (LZ4F_isError(LZ4F_createDecompressionContext(&raw_context, LZ4F_VERSION)) != 0U) {
        throw osi::TraceError("No lz4 decompression context can be created.");
    }
    const std::unique_ptr<LZ4F_dctx, Lz4ContextDeleter> context(raw_context);
    std::string records = Allocate(uncompressed_size);
    std::size_t written = 0;
    std::size_t read = 0;
    std::size_t hint = 1;
    // A frame is decompressed in several calls if it does not fit at once; a hint of 0 marks the end of the frame.
    while (hint != 0 && read < compressed.size()) {
        std::size_t destination_size = records.size() - written;
        std::size_t source_size = compressed.size() - read;
        hint = LZ4F_decompress(context.get(), records.data() + written, &destination_size, compressed.data() + read, &source_size, nullptr);
        if (LZ4F_isError(hint) != 0U) {
            throw osi::TraceError(std::string("An MCAP chunk cannot be decompressed with lz4: ") + LZ4F_getErrorName(hint) + ".");
        }
        written += destination_size;
        read += source_size;
        if (destination_size == 0 && source_size == 0) {
            break;  // no progress: the output is full but the frame is not complete
        }
    }
    if (hint != 0 || written != records.size()) {
        throw osi::TraceError("An MCAP chunk does not decompress with lz4 to the stated " + std::to_string(uncompressed_size) + " bytes.");
    }
    return records;
}

}  // namespace

std::string DecompressMcapChunk(const std::string& compression, const std::string_view compressed, const std::uint64_t uncompressed_size) {
    if (compression == "zstd") {
        return DecompressZstd(compressed, uncompressed_size);
    }
    if (compression == "lz4") {
        return DecompressLz4(compressed, uncompressed_size);
    }
    throw osi::TraceError("An MCAP chunk is compressed with \"" + compression + "\"; OSI trace files use zstd, lz4 or no compression.");
}

}  // namespace vecosim::compression
