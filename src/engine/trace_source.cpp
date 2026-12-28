// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/trace_source.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>

#include "compression/mcap_decompression.h"
#include "osi/mcap_file.h"
#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"

namespace vecosim::engine {

namespace {

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

class BinaryTraceSource final : public TraceSource {
   public:
    // The OSI version is taken from the first message, which states it exactly; the file name only has its digits.
    BinaryTraceSource(const std::filesystem::path& path, const osi::OsiMessageType type, std::string name_version)
        : reader_(path, type), path_(path), osi_version_(std::move(name_version)) {
        if (reader_.FrameCount() > 0) {
            const osi3::InterfaceVersion version = reader_.ReadHeader(0).version;
            if (version.version_major() != 0 || version.version_minor() != 0 || version.version_patch() != 0) {
                osi_version_ = std::to_string(version.version_major()) + "." + std::to_string(version.version_minor()) + "." + std::to_string(version.version_patch());
            }
        }
    }

    [[nodiscard]] osi::OsiMessageType MessageType() const override { return reader_.MessageType(); }

    [[nodiscard]] std::string OsiVersion() const override { return osi_version_; }

    [[nodiscard]] std::string Description() const override { return path_.u8string(); }

    std::optional<std::string> Next() override {
        if (next_ >= reader_.FrameCount()) {
            return std::nullopt;
        }
        return reader_.ReadMessage(next_++);
    }

   private:
    osi::TraceReader reader_;
    std::filesystem::path path_;
    std::string osi_version_;
    std::size_t next_ = 0;
};

class McapTraceSource final : public TraceSource {
   public:
    McapTraceSource(const std::filesystem::path& path, const std::string& channel) : file_(path, compression::DecompressMcapChunk), path_(path) {
        try {
            channel_ = osi::SelectOsiChannel(file_.OsiChannels(), channel);
        } catch (const osi::TraceError& error) {
            throw osi::TraceError(path.u8string() + ": " + error.what());
        }
        channel_ids_.insert(channel_.id);
    }

    [[nodiscard]] osi::OsiMessageType MessageType() const override { return channel_.type; }

    [[nodiscard]] std::string OsiVersion() const override { return channel_.osi_version; }

    [[nodiscard]] std::string Description() const override { return "channel \"" + channel_.topic + "\" of " + path_.u8string(); }

    std::optional<std::string> Next() override {
        std::optional<osi::McapMessage> message = file_.NextMessage(channel_ids_);
        if (!message) {
            return std::nullopt;
        }
        return std::move(message->data);
    }

   private:
    osi::McapFile file_;
    std::filesystem::path path_;
    osi::McapOsiChannel channel_;
    std::set<std::uint16_t> channel_ids_;
};

}  // namespace

std::unique_ptr<TraceSource> OpenTraceSource(const std::filesystem::path& path, const std::string& channel) {
    const std::string extension = LowerExtension(path);
    if (extension == ".mcap") {
        return std::make_unique<McapTraceSource>(path, channel);
    }
    if (extension == ".osi") {
        if (!channel.empty()) {
            throw osi::TraceError("A channel is set, but " + path.u8string() + " is a single channel trace file (.osi).");
        }
        const std::optional<osi::OsiMessageType> type = osi::MessageTypeFromTraceFileName(path);
        if (!type) {
            throw osi::TraceError("The name of " + path.filename().u8string() +
                                  " does not say which OSI messages it holds: a binary trace file is named after the OSI trace file naming convention, e.g. "
                                  "<timestamp>_sv_<versions>_<frames>_<name>.osi for SensorView.");
        }
        const std::optional<osi::TraceFileNameParts> parts = osi::ParseTraceFileName(path.filename().u8string());
        return std::make_unique<BinaryTraceSource>(path, *type, parts ? parts->osi_version : std::string());
    }
    if (extension == ".txth") {
        throw osi::TraceError(path.filename().u8string() + " is a plain-text trace file (.txth), which OSI defines for reading by humans only; it cannot be played.");
    }
    throw osi::TraceError(path.filename().u8string() + " is no OSI trace file; the trace player plays binary (.osi) and multi channel (.mcap) trace files.");
}

}  // namespace vecosim::engine
