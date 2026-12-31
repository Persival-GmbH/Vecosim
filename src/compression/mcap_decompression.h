// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COMPRESSION_MCAP_DECOMPRESSION_H_
#define VECOSIM_COMPRESSION_MCAP_DECOMPRESSION_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace vecosim::compression {

/**
 * @brief Decompresses the records of an MCAP chunk; an osi::McapDecompressor for osi::McapFile.
 *
 * OSI multi channel trace files compress their chunks with zstd or lz4 (LZ4 frame format), or not at all.
 *
 * @param compression The compression named in the chunk: "zstd" or "lz4".
 * @param compressed The compressed records.
 * @param uncompressed_size The size of the records uncompressed, as the chunk states it.
 * @return The uncompressed records.
 * @throws osi::TraceError for another compression, or if the records cannot be decompressed to the stated size.
 */
std::string DecompressMcapChunk(const std::string& compression, std::string_view compressed, std::uint64_t uncompressed_size);

}  // namespace vecosim::compression

#endif  // VECOSIM_COMPRESSION_MCAP_DECOMPRESSION_H_
