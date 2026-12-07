// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_NET_TCP_CONNECTION_SETTINGS_H_
#define VECOSIM_NET_TCP_CONNECTION_SETTINGS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "osi/osi_message_type.h"

namespace vecosim::net {

/**
 * @brief ZeroMQ message pattern of a TCP input. Vecosim always connects; the sender binds.
 */
enum class MessagePattern : std::uint8_t {
    kPushPull,     ///< The sender pushes (ZMQ_PUSH), Vecosim pulls (ZMQ_PULL). The sender does not wait for Vecosim.
    kClientServer  ///< Vecosim requests every message (ZMQ_REQ sends "ready"), the sender replies (ZMQ_REP).
};

/// Host the TCP input connects to by default.
inline constexpr std::string_view kDefaultHost = "127.0.0.1";
/// Port the TCP input connects to by default.
inline constexpr std::uint16_t kDefaultPort = 3456;
/// Request a client sends in the client/server pattern for every message.
inline constexpr std::string_view kReadyRequest = "ready";

/**
 * @brief Where and how the TCP input receives OSI messages.
 */
struct TcpConnectionSettings {
    std::string host {kDefaultHost};                              ///< IPv4 address or host name of the sender.
    std::uint16_t port = kDefaultPort;                            ///< TCP port the sender binds.
    osi::OsiMessageType type = osi::OsiMessageType::kSensorData;  ///< Type of the received messages.
    MessagePattern pattern = MessagePattern::kPushPull;           ///< ZeroMQ message pattern.

    /// @return True if all fields are equal.
    bool operator==(const TcpConnectionSettings& other) const;
    /// @return True if any field differs.
    bool operator!=(const TcpConnectionSettings& other) const;
};

/**
 * @brief Returns the display name of a message pattern, e.g. "Push/Pull".
 * @param pattern The pattern.
 * @return The display name.
 */
std::string_view ToString(MessagePattern pattern);

/**
 * @brief Returns the ZeroMQ endpoint of the settings.
 * @param settings The settings.
 * @return The endpoint, e.g. "tcp://127.0.0.1:3456".
 */
std::string Endpoint(const TcpConnectionSettings& settings);

/**
 * @brief Checks a host: a dotted IPv4 address (each part 0 to 255, no leading zeros) or a host name such as
 * "localhost" (letters, digits, hyphens and dots; parts of at most 63 characters, not starting or ending with a
 * hyphen). Text consisting only of digits and dots must be a valid IPv4 address.
 * @param host The host.
 * @return True if the host is valid.
 */
bool IsValidHost(std::string_view host);

/**
 * @brief Parses a TCP port.
 * @param text Decimal port number without sign or leading zeros.
 * @return The port from 1 to 65535, or no value if the text is not such a number.
 */
std::optional<std::uint16_t> ParsePort(std::string_view text);

/**
 * @brief Parses the short name of a message type used on the command line.
 * @param text "sd" (SensorData), "sv" (SensorView) or "gt" (GroundTruth).
 * @return The message type, or no value for any other text.
 */
std::optional<osi::OsiMessageType> ParseMessageTypeShortName(std::string_view text);

/**
 * @brief Parses the short name of a message pattern used on the command line.
 * @param text "pp" (push/pull) or "cs" (client/server).
 * @return The pattern, or no value for any other text.
 */
std::optional<MessagePattern> ParsePatternShortName(std::string_view text);

/**
 * @brief Result of parsing the TCP connection given on the command line.
 */
struct TcpArgumentsResult {
    std::optional<TcpConnectionSettings> settings;  ///< The settings, if all arguments are valid.
    std::string error;                              ///< What is wrong, if an argument is invalid.
};

/**
 * @brief Parses the arguments of `--tcp-connection <host> <port> <sd|sv|gt> <pp|cs>`.
 * @param host Host of the sender.
 * @param port Port of the sender.
 * @param type Short name of the message type.
 * @param pattern Short name of the message pattern.
 * @return The settings, or an error message naming the invalid argument.
 */
TcpArgumentsResult ParseTcpConnectionArguments(std::string_view host, std::string_view port, std::string_view type, std::string_view pattern);

}  // namespace vecosim::net

#endif  // VECOSIM_NET_TCP_CONNECTION_SETTINGS_H_
