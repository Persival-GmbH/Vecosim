// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_TRACE_SOURCE_H_
#define VECOSIM_ENGINE_TRACE_SOURCE_H_

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "osi/osi_message_type.h"

namespace vecosim::engine {

/**
 * @brief The OSI messages of one stream of a trace file, read one after the other.
 *
 * Opened with OpenTraceSource(); a test can implement it with messages in memory.
 */
class TraceSource {
   public:
    TraceSource() = default;
    virtual ~TraceSource() = default;
    TraceSource(const TraceSource&) = delete;
    TraceSource(TraceSource&&) = delete;
    TraceSource& operator=(const TraceSource&) = delete;
    TraceSource& operator=(TraceSource&&) = delete;

    /// @return The message type of the stream.
    [[nodiscard]] virtual osi::OsiMessageType MessageType() const = 0;

    /// @return The OSI version of the stream, e.g. "3.8.0": for an `.osi` file from its first message (else the digits of
    /// its name, e.g. "380"), for an `.mcap` file from the channel metadata; empty if neither states one.
    [[nodiscard]] virtual std::string OsiVersion() const = 0;

    /// @return What is played, for messages: the file, and for an MCAP file the channel.
    [[nodiscard]] virtual std::string Description() const = 0;

    /**
     * @brief Reads the next message.
     * @return The serialized message, or no value after the last one.
     * @throws osi::TraceError if the file cannot be read.
     */
    virtual std::optional<std::string> Next() = 0;
};

/**
 * @brief Opens the stream of a trace file to play.
 *
 * - `.osi` (single channel binary trace): the message type comes from the file name, which follows the OSI trace file
 *   naming convention (e.g. `20260101T120000Z_sv_380_3210_120_esmini.osi`); the OSI version from the first message.
 * - `.mcap` (multi channel trace): the channel named by `channel`, or the only OSI channel of the file if `channel` is
 *   empty; its schema gives the message type and its metadata the OSI version. Compressed chunks (zstd, lz4) are read.
 *
 * @param path The trace file.
 * @param channel The MCAP channel (topic) to play; must be empty for an `.osi` file.
 * @return The source.
 * @throws osi::TraceError if the file cannot be opened, has another extension, names no known message type in its
 *         name (`.osi`), or has no matching OSI channel (`.mcap`). The message says how to fix it.
 */
std::unique_ptr<TraceSource> OpenTraceSource(const std::filesystem::path& path, const std::string& channel);

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_TRACE_SOURCE_H_
