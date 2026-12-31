// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/mcap_trace_reader.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string_view>
#include <utility>

#include "osi/osi_normalization.h"

namespace vecosim::osi {

namespace {

McapOsiChannel SelectChannel(const McapFile& file, const std::filesystem::path& path, const std::string& channel) {
    try {
        return SelectOsiChannel(file.OsiChannels(), channel);
    } catch (const TraceError& error) {
        throw TraceError(path.u8string() + ": " + error.what());
    }
}

}  // namespace

McapTraceReader::McapTraceReader(const std::filesystem::path& path, const std::string& channel, McapDecompressor decompressor, const IndexingCancelled& cancelled)
    : file_(path, std::move(decompressor)), path_(path), channel_(SelectChannel(file_, path, channel)) {
    const std::set<std::uint16_t> channel_ids {channel_.id};
    McapMessageLocation location;
    while (!cancelled || !cancelled()) {
        std::optional<McapMessage> message = file_.NextMessage(channel_ids, &location);
        if (!message) {
            break;
        }
        frames_.push_back(Frame {location, ScanMessageHeader(message->data.data(), message->data.size(), channel_.type)});
    }
    truncated_tail_ = file_.HasTruncatedTail();
}

osi3::SensorData McapTraceReader::ReadFrame(const std::size_t index) {
    const std::string buffer = ReadMessage(index);
    auto sensor_data = ParseNormalized(buffer.data(), buffer.size(), channel_.type);
    if (!sensor_data) {
        throw TraceError("Frame " + std::to_string(index) + " of channel \"" + channel_.topic + "\" of " + path_.u8string() + " is not a valid " +
                         std::string(ToString(channel_.type)) + " message");
    }
    return std::move(*sensor_data);
}

std::string McapTraceReader::ReadMessage(const std::size_t index) { return file_.ReadMessageAt(frames_.at(index).location).data; }

MessageHeader McapTraceReader::ReadHeader(const std::size_t index) {
    const Frame& frame = frames_.at(index);
    if (!frame.header) {
        throw TraceError("Frame " + std::to_string(index) + " of channel \"" + channel_.topic + "\" of " + path_.u8string() + " is not a valid " +
                         std::string(ToString(channel_.type)) + " message");
    }
    return *frame.header;
}

bool IsMcapPath(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension == ".mcap";
}

bool IsMcapFile(const std::filesystem::path& path) { return IsMcapPath(path) || StartsWithMcapMagic(path); }

std::unique_ptr<TraceFrameReader> OpenTraceFrameReader(const std::filesystem::path& path, const OsiMessageType type, const std::string& channel, McapDecompressor decompressor,
                                                       const IndexingCancelled& cancelled) {
    if (IsMcapFile(path)) {
        return std::make_unique<McapTraceReader>(path, channel, std::move(decompressor), cancelled);
    }
    return std::make_unique<TraceReader>(path, type);
}

}  // namespace vecosim::osi
