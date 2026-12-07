// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_MESSAGE_HEADER_H_
#define VECOSIM_OSI_MESSAGE_HEADER_H_

#include <cstddef>
#include <cstdint>
#include <optional>

#include "osi_version.pb.h"

#include "osi/osi_message_type.h"

#include <google/protobuf/io/zero_copy_stream.h>

namespace vecosim::osi {

/**
 * @brief The header fields of a serialized top-level OSI message: its interface version and timestamp.
 */
struct MessageHeader {
    osi3::InterfaceVersion version;         ///< Interface version; the default (0.0.0) if the message has none.
    std::optional<std::int64_t> timestamp;  ///< Timestamp in nanoseconds; no value if the message has none or it is invalid.
};

/**
 * @brief Reads the version and timestamp of a serialized GroundTruth, SensorView or SensorData message without
 * parsing the rest.
 *
 * Only the top-level fields are walked; all other fields are skipped through ZeroCopyInputStream::Skip(), so large
 * fields like point clouds are neither copied nor parsed. Repeated occurrences of a field are merged as a full parse
 * would. The results equal OriginalVersionOf() and OriginalTimestampOf() of the fully parsed message. Contents of the
 * skipped fields are not checked, so a message accepted here may still fail ParseNormalized().
 *
 * @param input The serialized message; read up to its end.
 * @param type Type of the serialized message.
 * @return The header, or no value if the top-level structure of the message is malformed or the input ends early.
 */
std::optional<MessageHeader> ScanMessageHeader(google::protobuf::io::ZeroCopyInputStream& input, OsiMessageType type);

/**
 * @brief Reads the version and timestamp of a serialized message in memory; see the stream overload.
 * @param data Serialized message.
 * @param size Size of the serialized message in bytes.
 * @param type Type of the serialized message.
 * @return The header, or no value if the top-level structure of the message is malformed.
 */
std::optional<MessageHeader> ScanMessageHeader(const char* data, std::size_t size, OsiMessageType type);

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_MESSAGE_HEADER_H_
