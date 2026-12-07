// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_NET_OSI_DECODING_H_
#define VECOSIM_NET_OSI_DECODING_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "osi_sensordata.pb.h"

#include "osi/message_arena_pool.h"
#include "osi/osi_message_type.h"
#include "report/reporter.h"

namespace vecosim::net {

/// Why a received message could not be decoded.
enum class DecodeError : std::uint8_t {
    kEmpty,       ///< The message has no bytes.
    kUnreadable,  ///< The bytes are no serialized message of the expected type.
};

/// A received message, normalized to SensorData.
struct DecodedMessage {
    std::shared_ptr<const osi3::SensorData> sensor_data;  ///< The normalized message, on an arena of the pool it was decoded with; never nullptr.
    std::optional<std::int64_t> timestamp;                ///< The original message's timestamp in nanoseconds, if it has one.
};

/**
 * @brief The OSI version check of a stream: pending for its first message, and again when the stream may
 * come from a restarted sender.
 */
struct VersionCheck {
    bool pending = true;  ///< Whether the next decoded message is checked.
};

/**
 * @brief Decodes a received OSI message and normalizes it to SensorData on an arena of the pool, without the
 * version check; may run on any thread.
 *
 * @param bytes The serialized message.
 * @param type The OSI message type of the stream.
 * @param pool The stream's pool; the message holds it.
 * @return The normalized message, or why it could not be decoded.
 */
std::variant<DecodedMessage, DecodeError> Decode(std::string_view bytes, osi::OsiMessageType type, osi::MessageArenaPool& pool);

/**
 * @brief Checks the interface version of a decoded message if the stream's version check is pending: compares
 * it with the built-in one, submits the result (if any) to the reporter, and ends the pending check.
 *
 * @param sensor_data The normalized message.
 * @param type The OSI message type of the stream.
 * @param version_check The stream's version check.
 * @param reporter Receives the result of the version check.
 * @param source Source of the version report, e.g. the endpoint or the stream name.
 */
void CheckVersionIfPending(const osi3::SensorData& sensor_data, osi::OsiMessageType type, VersionCheck& version_check, report::Reporter& reporter, const std::string& source);

/**
 * @brief Decodes a received OSI message and normalizes it to SensorData, shared by every network input (the
 * TCP input and the engine link): Decode(), then CheckVersionIfPending() for a decoded message.
 *
 * Decoding problems are returned, not reported, so the caller can give a hint that fits its input.
 *
 * @param bytes The serialized message.
 * @param type The OSI message type of the stream.
 * @param pool The stream's pool; the message holds it.
 * @param version_check The stream's version check.
 * @param reporter Receives the result of the version check.
 * @param source Source of the version report, e.g. the endpoint or the stream name.
 * @return The normalized message, or why it could not be decoded.
 */
std::variant<DecodedMessage, DecodeError> DecodeAndNormalize(std::string_view bytes, osi::OsiMessageType type, osi::MessageArenaPool& pool, VersionCheck& version_check,
                                                             report::Reporter& reporter, const std::string& source);

}  // namespace vecosim::net

#endif  // VECOSIM_NET_OSI_DECODING_H_
