// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_TRACE_FILE_NAME_H_
#define VECOSIM_OSI_TRACE_FILE_NAME_H_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "osi/osi_message_type.h"

namespace vecosim::osi {

/**
 * @brief Determines the message type of a trace file from its name.
 *
 * Follows the OSI trace file naming convention
 * `<timestamp>_<type>_<osi version>_<protobuf version>_<number of frames>_<custom>.osi` (or `.mcap`), where the type is one of the
 * abbreviations of ShortName() (`gt`, `sv`, `sd`, `tu`, ...). Only the first two fields are read, so a trace with
 * `incomplete` instead of the number of frames is detected as well. Callers that display traces check the type
 * with IsDisplayable().
 *
 * @param path Path of the trace file.
 * @return The message type, or no value if the name does not follow the convention.
 */
std::optional<OsiMessageType> MessageTypeFromTraceFileName(const std::filesystem::path& path);

/// The format of a trace file, which gives its extension.
enum class TraceFileFormat : std::uint8_t {
    kBinary,  ///< Single channel binary trace file, `.osi`.
    kMcap,    ///< Multi channel trace file (MCAP), `.mcap`.
};

/**
 * @param format The format.
 * @return Its name as stored in a system file: "osi" or "mcap".
 */
std::string_view ToString(TraceFileFormat format);

/**
 * @param name "osi" or "mcap".
 * @return The format, or no value for another name.
 */
std::optional<TraceFileFormat> TraceFileFormatFromName(std::string_view name);

/**
 * @param format The format.
 * @return Its file extension with the dot: ".osi" or ".mcap".
 */
std::string_view TraceFileExtension(TraceFileFormat format);

/// The fields of a trace file name (OSI trace file naming convention).
struct TraceFileNameParts {
    std::string timestamp;                              ///< Start of the recording in UTC, `YYYYMMDDTHHMMSSZ` (FormatTraceTimestamp()).
    OsiMessageType type = OsiMessageType::kSensorView;  ///< Message type.
    std::string osi_version;                            ///< OSI version as written, e.g. "3.8.0"; empty if unknown.
    std::string protobuf_version;                       ///< Protobuf version as written, e.g. "3.21.12" (ProtobufVersion()).
    std::optional<std::size_t> frames;                  ///< Number of frames; no value while the recording is not closed cleanly.
    std::string custom;                                 ///< Free part, e.g. the trace writer's name.
    TraceFileFormat format = TraceFileFormat::kBinary;  ///< File format, which gives the extension.
};

/// The frame count field of a trace that was not closed cleanly.
inline constexpr std::string_view kIncompleteFrameCount = "incomplete";

/**
 * @brief Formats a trace file name.
 *
 * Versions are written as digits without dots ("3.8.0" -> "380"; an unknown version as "0"). The frame count is
 * kIncompleteFrameCount if there is none. The custom part is sanitized (SanitizeTraceNamePart()); if it is empty, the
 * name ends after the frame count.
 *
 * @param parts The fields.
 * @return The file name with the extension of the format, e.g. `20261113T101500Z_sv_380_32112_100_writer.osi`.
 */
std::string FormatTraceFileName(const TraceFileNameParts& parts);

/**
 * @brief Splits a trace file name into its fields; the inverse of FormatTraceFileName().
 *
 * Versions are returned as their digits ("380"), the custom part as written.
 *
 * @param file_name The file name (without folder).
 * @return The fields, or no value if the name does not follow the convention: a timestamp of the form
 *         `YYYYMMDDTHHMMSSZ`, a known type, digits for both versions, digits or kIncompleteFrameCount for the frame
 *         count, and the extension `.osi` or `.mcap` (which sets the format).
 */
std::optional<TraceFileNameParts> ParseTraceFileName(std::string_view file_name);

/**
 * @brief Formats a time as the timestamp of a trace file name.
 * @param time The time.
 * @return The time in UTC as `YYYYMMDDTHHMMSSZ`.
 */
std::string FormatTraceTimestamp(std::chrono::system_clock::time_point time);

/**
 * @brief Keeps a version's digits, e.g. "3.8.0" -> "380".
 * @param version The version text.
 * @return The digits; "0" if there are none.
 */
std::string VersionDigits(std::string_view version);

/**
 * @brief Makes a text usable as the custom part of a trace file name: letters, digits, `-`, `_` and `.` are kept, every
 * other character (path separators, spaces, non-ASCII) becomes `-`.
 * @param text The text.
 * @return The sanitized text.
 */
std::string SanitizeTraceNamePart(std::string_view text);

/// @return The version of the protobuf library Vecosim is built with, e.g. "3.21.12".
std::string ProtobufVersion();

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_TRACE_FILE_NAME_H_
