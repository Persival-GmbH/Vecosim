// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/trace_file_name.h"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <exception>
#include <iomanip>
#include <sstream>
#include <string>

#include <google/protobuf/stubs/common.h>
// Newer protobuf releases define the version in runtime_version.h only.
#if !defined(GOOGLE_PROTOBUF_VERSION) && __has_include(<google/protobuf/runtime_version.h>)
#include <google/protobuf/runtime_version.h>
#endif

namespace vecosim::osi {

namespace {

constexpr int kVersionPartFactor = 1000;
// major * 10^6 + minor * 10^3 + patch
#if defined(GOOGLE_PROTOBUF_VERSION)
constexpr int kProtobufVersion = GOOGLE_PROTOBUF_VERSION;
#else
constexpr int kProtobufVersion = PROTOBUF_VERSION;
#endif

bool IsNamePartCharacter(const char character) {
    const auto byte = static_cast<unsigned char>(character);
    return byte < 0x80U && (std::isalnum(byte) != 0 || character == '-' || character == '_' || character == '.');
}

constexpr std::string_view kBinaryExtension = ".osi";
constexpr std::string_view kMcapExtension = ".mcap";

bool EndsWith(const std::string_view text, const std::string_view suffix) { return text.size() > suffix.size() && text.substr(text.size() - suffix.size()) == suffix; }

constexpr std::size_t kTimestampLength = 16;  // YYYYMMDDTHHMMSSZ
constexpr std::size_t kDatePartLength = 8;

bool IsDigits(const std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](const char character) { return std::isdigit(static_cast<unsigned char>(character)) != 0; });
}

bool IsTimestamp(const std::string_view text) {
    return text.size() == kTimestampLength && IsDigits(text.substr(0, kDatePartLength)) && text[kDatePartLength] == 'T' &&
           IsDigits(text.substr(kDatePartLength + 1, kTimestampLength - kDatePartLength - 2)) && text.back() == 'Z';
}

// Removes the next field up to '_' (or the end) from text.
std::string_view NextField(std::string_view& text) {
    const std::size_t end = text.find('_');
    const std::string_view field = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    return field;
}

}  // namespace

std::string_view ToString(const TraceFileFormat format) { return format == TraceFileFormat::kMcap ? "mcap" : "osi"; }

std::optional<TraceFileFormat> TraceFileFormatFromName(const std::string_view name) {
    if (name == "osi") {
        return TraceFileFormat::kBinary;
    }
    if (name == "mcap") {
        return TraceFileFormat::kMcap;
    }
    return std::nullopt;
}

std::string_view TraceFileExtension(const TraceFileFormat format) { return format == TraceFileFormat::kMcap ? kMcapExtension : kBinaryExtension; }

std::optional<TraceFileNameParts> ParseTraceFileName(std::string_view file_name) {
    TraceFileFormat format = TraceFileFormat::kBinary;
    if (EndsWith(file_name, kMcapExtension)) {
        format = TraceFileFormat::kMcap;
    } else if (!EndsWith(file_name, kBinaryExtension)) {
        return std::nullopt;
    }
    file_name.remove_suffix(TraceFileExtension(format).size());
    const bool has_custom = std::count(file_name.begin(), file_name.end(), '_') >= 5;
    const std::string_view timestamp = NextField(file_name);
    const std::string_view type = NextField(file_name);
    const std::string_view osi_version = NextField(file_name);
    const std::string_view protobuf_version = NextField(file_name);
    const std::string_view frames = NextField(file_name);
    const std::optional<OsiMessageType> message_type = MessageTypeFromShortName(type);
    if (!IsTimestamp(timestamp) || !message_type || !IsDigits(osi_version) || !IsDigits(protobuf_version) || (frames != kIncompleteFrameCount && !IsDigits(frames))) {
        return std::nullopt;
    }
    TraceFileNameParts parts {
        std::string(timestamp), *message_type, std::string(osi_version), std::string(protobuf_version), std::nullopt, has_custom ? std::string(file_name) : std::string(), format};
    if (frames != kIncompleteFrameCount) {
        try {
            parts.frames = static_cast<std::size_t>(std::stoull(std::string(frames)));
        } catch (const std::exception&) {
            return std::nullopt;  // too many digits
        }
    }
    return parts;
}

std::optional<OsiMessageType> MessageTypeFromTraceFileName(const std::filesystem::path& path) {
    std::istringstream parts(path.stem().u8string());
    std::string timestamp;
    std::string type;
    if (!std::getline(parts, timestamp, '_') || !std::getline(parts, type, '_')) {
        return std::nullopt;
    }
    return MessageTypeFromShortName(type);
}

std::string FormatTraceFileName(const TraceFileNameParts& parts) {
    std::string name = parts.timestamp + "_" + std::string(ShortName(parts.type)) + "_" + VersionDigits(parts.osi_version) + "_" + VersionDigits(parts.protobuf_version) + "_" +
                       (parts.frames ? std::to_string(*parts.frames) : std::string(kIncompleteFrameCount));
    const std::string custom = SanitizeTraceNamePart(parts.custom);
    if (!custom.empty()) {
        name += "_" + custom;
    }
    return name + std::string(TraceFileExtension(parts.format));
}

std::string FormatTraceTimestamp(const std::chrono::system_clock::time_point time) {
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::tm utc {};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    std::ostringstream stream;
    stream << std::put_time(&utc, "%Y%m%dT%H%M%SZ");
    return stream.str();
}

std::string VersionDigits(const std::string_view version) {
    std::string digits;
    for (const char character : version) {
        if (std::isdigit(static_cast<unsigned char>(character)) != 0) {
            digits += character;
        }
    }
    return digits.empty() ? "0" : digits;
}

std::string SanitizeTraceNamePart(const std::string_view text) {
    std::string sanitized;
    sanitized.reserve(text.size());
    for (const char character : text) {
        sanitized += IsNamePartCharacter(character) ? character : '-';
    }
    return sanitized;
}

std::string ProtobufVersion() {
    constexpr int kVersion = kProtobufVersion;
    return std::to_string(kVersion / (kVersionPartFactor * kVersionPartFactor)) + "." + std::to_string(kVersion / kVersionPartFactor % kVersionPartFactor) + "." +
           std::to_string(kVersion % kVersionPartFactor);
}

}  // namespace vecosim::osi
