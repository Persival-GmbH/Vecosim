// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/message_header.h"

#include <limits>

#include "osi_common.pb.h"
#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"

#include "osi/osi_normalization.h"

#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/io/zero_copy_stream_impl_lite.h>

namespace vecosim::osi {

namespace {

using google::protobuf::io::CodedInputStream;

// Protobuf wire format: a tag is the field number shifted left by three bits, or'ed with the wire type.
constexpr int kTagTypeBits = 3;
constexpr std::uint32_t kTagTypeMask = (1U << kTagTypeBits) - 1;
constexpr std::uint32_t kWireTypeVarint = 0;
constexpr std::uint32_t kWireTypeFixed64 = 1;
constexpr std::uint32_t kWireTypeLengthDelimited = 2;
constexpr std::uint32_t kWireTypeStartGroup = 3;
constexpr std::uint32_t kWireTypeEndGroup = 4;
constexpr std::uint32_t kWireTypeFixed32 = 5;
constexpr int kFixed64Size = 8;
constexpr int kFixed32Size = 4;
// Same nesting limit as protobuf's parser, so deeply nested groups in malformed data cannot exhaust the stack.
constexpr int kMaxGroupDepth = 100;

struct HeaderFieldNumbers {
    int version = 0;
    int timestamp = 0;
};

// The other top-level messages (TrafficUpdate, TrafficCommand, ...) have the version in field 1 and the timestamp in
// field 2 as well (OSI 3.x); named here so that their generated headers need not be included.
constexpr int kCommonVersionFieldNumber = 1;
constexpr int kCommonTimestampFieldNumber = 2;

HeaderFieldNumbers FieldNumbersOf(const OsiMessageType type) {
    switch (type) {
        case OsiMessageType::kGroundTruth:
            return {osi3::GroundTruth::kVersionFieldNumber, osi3::GroundTruth::kTimestampFieldNumber};
        case OsiMessageType::kSensorView:
            return {osi3::SensorView::kVersionFieldNumber, osi3::SensorView::kTimestampFieldNumber};
        case OsiMessageType::kSensorData:
            break;
        case OsiMessageType::kSensorViewConfiguration:
            // Has a version, but no timestamp; field number 0 never occurs.
            return {kCommonVersionFieldNumber, 0};
        case OsiMessageType::kTrafficCommand:
        case OsiMessageType::kTrafficCommandUpdate:
        case OsiMessageType::kTrafficUpdate:
        case OsiMessageType::kMotionRequest:
        case OsiMessageType::kStreamingUpdate:
        case OsiMessageType::kHostVehicleData:
            return {kCommonVersionFieldNumber, kCommonTimestampFieldNumber};
    }
    return {osi3::SensorData::kVersionFieldNumber, osi3::SensorData::kTimestampFieldNumber};
}

std::uint32_t WireTypeOf(const std::uint32_t tag) { return tag & kTagTypeMask; }

int FieldNumberOf(const std::uint32_t tag) { return static_cast<int>(tag >> kTagTypeBits); }

bool SkipField(CodedInputStream& input, std::uint32_t tag, int depth);

// Skips the fields of a group up to its end tag.
bool SkipGroup(CodedInputStream& input, const int field_number, const int depth) {
    if (depth >= kMaxGroupDepth) {
        return false;
    }
    for (;;) {
        const std::uint32_t tag = input.ReadTag();
        if (tag == 0) {
            return false;
        }
        if (WireTypeOf(tag) == kWireTypeEndGroup) {
            return FieldNumberOf(tag) == field_number;
        }
        if (!SkipField(input, tag, depth + 1)) {
            return false;
        }
    }
}

// Skips one field; length-delimited fields are skipped without reading their bytes.
bool SkipField(CodedInputStream& input, const std::uint32_t tag, const int depth) {
    switch (WireTypeOf(tag)) {
        case kWireTypeVarint: {
            std::uint64_t value = 0;
            return input.ReadVarint64(&value);
        }
        case kWireTypeFixed64:
            return input.Skip(kFixed64Size);
        case kWireTypeFixed32:
            return input.Skip(kFixed32Size);
        case kWireTypeLengthDelimited: {
            std::uint32_t length = 0;
            return input.ReadVarint32(&length) && length <= static_cast<std::uint32_t>(std::numeric_limits<int>::max()) && input.Skip(static_cast<int>(length));
        }
        case kWireTypeStartGroup:
            return SkipGroup(input, FieldNumberOf(tag), depth);
        default:
            // An end tag without a group, or an invalid wire type.
            return false;
    }
}

// Merges an embedded message field into the message, as a full parse does for repeated occurrences.
bool MergeEmbeddedMessage(CodedInputStream& input, google::protobuf::MessageLite& message) {
    std::uint32_t length = 0;
    if (!input.ReadVarint32(&length) || length > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const CodedInputStream::Limit limit = input.PushLimit(static_cast<int>(length));
    const bool merged = message.MergePartialFromCodedStream(&input) && input.BytesUntilLimit() == 0;
    input.PopLimit(limit);
    return merged;
}

}  // namespace

std::optional<MessageHeader> ScanMessageHeader(google::protobuf::io::ZeroCopyInputStream& input, const OsiMessageType type) {
    const HeaderFieldNumbers fields = FieldNumbersOf(type);
    CodedInputStream coded(&input);
    MessageHeader header;
    osi3::Timestamp timestamp;
    bool has_timestamp = false;
    for (;;) {
        const std::uint32_t tag = coded.ReadTag();
        if (tag == 0) {
            break;
        }
        const int field_number = FieldNumberOf(tag);
        // A header field with an unexpected wire type is an unknown field to the full parser, so it is skipped here too.
        const bool is_message = WireTypeOf(tag) == kWireTypeLengthDelimited;
        bool read = false;
        if (is_message && field_number == fields.version) {
            read = MergeEmbeddedMessage(coded, header.version);
        } else if (is_message && field_number == fields.timestamp) {
            read = MergeEmbeddedMessage(coded, timestamp);
            has_timestamp = true;
        } else {
            read = SkipField(coded, tag, 0);
        }
        if (!read) {
            return std::nullopt;
        }
    }
    // ReadTag() also returns 0 for an invalid tag or a truncated stream; only a clean end of the input is valid.
    if (!coded.ConsumedEntireMessage()) {
        return std::nullopt;
    }
    if (has_timestamp) {
        header.timestamp = ToNanoseconds(timestamp);
    }
    return header;
}

std::optional<MessageHeader> ScanMessageHeader(const char* data, const std::size_t size, const OsiMessageType type) {
    if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    google::protobuf::io::ArrayInputStream input(data, static_cast<int>(size));
    return ScanMessageHeader(input, type);
}

}  // namespace vecosim::osi
