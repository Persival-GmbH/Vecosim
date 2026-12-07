// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/engine_link.h"

#include <cstdint>
#include <limits>

#include "version.h"

namespace vecosim::link {

namespace {

constexpr const char* kEngineSource = "engine";

// Protobuf's parsers take an int size.
bool FitsParser(const std::string_view bytes) { return bytes.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()); }

}  // namespace

std::string Encode(const proto::ControlMessage& message) { return message.SerializeAsString(); }

std::string Encode(const proto::DataHeader& header) { return header.SerializeAsString(); }

std::optional<proto::ControlMessage> DecodeControlMessage(const std::string_view bytes) {
    proto::ControlMessage message;
    if (!FitsParser(bytes) || !message.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) || message.body_case() == proto::ControlMessage::BODY_NOT_SET) {
        return std::nullopt;
    }
    return message;
}

std::optional<proto::DataHeader> DecodeDataHeader(const std::string_view bytes) {
    proto::DataHeader header;
    if (!FitsParser(bytes) || !header.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) || header.body_case() == proto::DataHeader::BODY_NOT_SET) {
        return std::nullopt;
    }
    return header;
}

std::optional<report::Report> CheckHello(const proto::Hello& hello, const SessionToken& token, const std::string& engine) {
    if (!token.Matches(hello.token())) {
        return report::Report {report::Severity::kError, kEngineSource, "The engine \"" + engine + "\" answered with a wrong session token.",
                               "Another program may have connected to Vecosim's engine port. Start the simulation again."};
    }
    if (hello.protocol_version() != kProtocolVersion) {
        return report::Report {report::Severity::kError, kEngineSource,
                               "The engine \"" + engine + "\" belongs to Vecosim " + hello.vecosim_version() + " and speaks protocol version " +
                                   std::to_string(hello.protocol_version()) + ", but this is Vecosim " + kVersion + " with protocol version " + std::to_string(kProtocolVersion) +
                                   ".",
                               "Reinstall Vecosim, so that the GUI and its engine come from the same version."};
    }
    return std::nullopt;
}

proto::Time ToProto(const cosim::Rational& time) {
    proto::Time message;
    message.set_numerator(time.Numerator());
    message.set_denominator(time.Denominator());
    return message;
}

std::optional<cosim::Rational> FromProto(const proto::Time& time) {
    // -2^63 has no positive counterpart; Rational cannot represent it.
    if (time.denominator() <= 0 || time.numerator() == std::numeric_limits<std::int64_t>::min()) {
        return std::nullopt;
    }
    return cosim::Rational(time.numerator(), time.denominator());
}

proto::Pacing ToProto(const cosim::PacingMode pacing) { return pacing == cosim::PacingMode::kUnlimited ? proto::PACING_UNLIMITED : proto::PACING_REAL_TIME_LIMITED; }

cosim::PacingMode FromProto(const proto::Pacing pacing) { return pacing == proto::PACING_UNLIMITED ? cosim::PacingMode::kUnlimited : cosim::PacingMode::kRealTimeLimited; }

proto::EndType ToProto(const cosim::EndType end_type) { return end_type == cosim::EndType::kEndTime ? proto::END_TYPE_END_TIME : proto::END_TYPE_FIRST_COMPONENT; }

cosim::EndType FromProto(const proto::EndType end_type) { return end_type == proto::END_TYPE_END_TIME ? cosim::EndType::kEndTime : cosim::EndType::kFirstComponent; }

proto::RunResult ToProto(const cosim::RunResult result) {
    switch (result) {
        case cosim::RunResult::kCompleted:
            return proto::RUN_RESULT_COMPLETED;
        case cosim::RunResult::kStoppedByComponent:
            return proto::RUN_RESULT_STOPPED_BY_COMPONENT;
        case cosim::RunResult::kInterrupted:
            return proto::RUN_RESULT_INTERRUPTED;
        case cosim::RunResult::kFailed:
            return proto::RUN_RESULT_FAILED;
    }
    return proto::RUN_RESULT_UNSPECIFIED;
}

std::optional<cosim::RunResult> FromProto(const proto::RunResult result) {
    switch (result) {
        case proto::RUN_RESULT_COMPLETED:
            return cosim::RunResult::kCompleted;
        case proto::RUN_RESULT_STOPPED_BY_COMPONENT:
            return cosim::RunResult::kStoppedByComponent;
        case proto::RUN_RESULT_INTERRUPTED:
            return cosim::RunResult::kInterrupted;
        case proto::RUN_RESULT_FAILED:
            return cosim::RunResult::kFailed;
        default:
            return std::nullopt;
    }
}

proto::EngineReport ToProto(const report::Report& report, const std::size_t occurrences) {
    proto::EngineReport message;
    switch (report.severity) {
        case report::Severity::kInfo:
            message.set_severity(proto::SEVERITY_INFO);
            break;
        case report::Severity::kWarning:
            message.set_severity(proto::SEVERITY_WARNING);
            break;
        case report::Severity::kError:
            message.set_severity(proto::SEVERITY_ERROR);
            break;
    }
    message.set_source(report.source);
    message.set_message(report.message);
    message.set_hint(report.hint);
    message.set_occurrences(occurrences);
    return message;
}

report::Report FromProto(const proto::EngineReport& report) {
    report::Severity severity = report::Severity::kError;
    if (report.severity() == proto::SEVERITY_INFO) {
        severity = report::Severity::kInfo;
    } else if (report.severity() == proto::SEVERITY_WARNING) {
        severity = report::Severity::kWarning;
    }
    return report::Report {severity, report.source(), report.message(), report.hint()};
}

}  // namespace vecosim::link
