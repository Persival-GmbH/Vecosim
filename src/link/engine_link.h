// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_ENGINE_LINK_H_
#define VECOSIM_LINK_ENGINE_LINK_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "cosim/rational.h"
#include "cosim/run_settings.h"
#include "cosim/simulation.h"
#include "link/engine_link.pb.h"
#include "link/session_token.h"
#include "report/report.h"

/**
 * @brief The link between the GUI and the engine process: its protocol (engine_link.proto), the
 * session token and the GUI's run state. Qt-free, used by both processes.
 */
namespace vecosim::link {

/// Version of the protocol in engine_link.proto; raised for every change that old readers would misread.
inline constexpr std::uint32_t kProtocolVersion = 1;

/**
 * @brief Serializes a control message.
 * @param message The message.
 * @return Its bytes, one ZeroMQ message on the control channel.
 */
std::string Encode(const proto::ControlMessage& message);

/**
 * @brief Serializes the header of a data message.
 * @param header The header.
 * @return Its bytes, the first part of a ZeroMQ message on the data channel.
 */
std::string Encode(const proto::DataHeader& header);

/**
 * @brief Reads a control message. Unknown fields (from a newer engine or GUI) are ignored.
 * @param bytes One ZeroMQ message of the control channel.
 * @return The message, or no value if the bytes are no control message or it has no body.
 */
std::optional<proto::ControlMessage> DecodeControlMessage(std::string_view bytes);

/**
 * @brief Reads the header of a data message. Unknown fields are ignored.
 * @param bytes The first part of a ZeroMQ message of the data channel.
 * @return The header, or no value if the bytes are no data header or it has no body.
 */
std::optional<proto::DataHeader> DecodeDataHeader(std::string_view bytes);

/**
 * @brief Checks the engine's first message: the session token and the protocol version.
 * @param hello The engine's Hello.
 * @param token The token of this run.
 * @param engine Path of the engine executable, for the hint.
 * @return An Error with source "engine" and a hint if the engine cannot be used; no value if it can.
 */
std::optional<report::Report> CheckHello(const proto::Hello& hello, const SessionToken& token, const std::string& engine);

/// @return The time as a protobuf message.
proto::Time ToProto(const cosim::Rational& time);

/**
 * @brief Reads a time.
 * @param time The message.
 * @return The time, or no value for a denominator that is not positive or a numerator of -2^63.
 */
std::optional<cosim::Rational> FromProto(const proto::Time& time);

/// @return The pacing mode as a protobuf enum.
proto::Pacing ToProto(cosim::PacingMode pacing);

/// @return The pacing mode of a protobuf enum; unknown values give Real-time limited, the GUI's default.
cosim::PacingMode FromProto(proto::Pacing pacing);

/// @return The end type as a protobuf enum.
proto::EndType ToProto(cosim::EndType end_type);

/// @return The end type of a protobuf enum; unknown values give First component, the default.
cosim::EndType FromProto(proto::EndType end_type);

/// @return The result of a run as a protobuf enum.
proto::RunResult ToProto(cosim::RunResult result);

/// @return The result of a run, or no value for RUN_RESULT_UNSPECIFIED and unknown values.
std::optional<cosim::RunResult> FromProto(proto::RunResult result);

/**
 * @brief Converts a report for the control channel.
 * @param report The report.
 * @param occurrences Number of identical reports it stands for.
 * @return The message.
 */
proto::EngineReport ToProto(const report::Report& report, std::size_t occurrences = 1);

/// @return The report of a message (its occurrences are in the message); unknown severities give Error.
report::Report FromProto(const proto::EngineReport& report);

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_ENGINE_LINK_H_
