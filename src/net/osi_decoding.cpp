// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/osi_decoding.h"

#include <utility>

#include "osi/osi_normalization.h"
#include "osi/osi_version_check.h"

namespace vecosim::net {

std::variant<DecodedMessage, DecodeError> Decode(const std::string_view bytes, const osi::OsiMessageType type, osi::MessageArenaPool& pool) {
    if (bytes.empty()) {
        return DecodeError::kEmpty;
    }
    std::shared_ptr<const osi3::SensorData> sensor_data = pool.Parse(bytes.data(), bytes.size(), type);
    if (!sensor_data) {
        return DecodeError::kUnreadable;
    }
    const std::optional<std::int64_t> timestamp = osi::OriginalTimestampOf(*sensor_data, type);
    return DecodedMessage {std::move(sensor_data), timestamp};
}

void CheckVersionIfPending(const osi3::SensorData& sensor_data, const osi::OsiMessageType type, VersionCheck& version_check, report::Reporter& reporter,
                           const std::string& source) {
    if (!version_check.pending) {
        return;
    }
    version_check.pending = false;
    if (const auto* version = osi::OriginalVersionOf(sensor_data, type)) {
        if (const auto version_report = osi::CheckInterfaceVersion(*version, osi::BuiltInOsiVersion(), source)) {
            reporter.Submit(*version_report);
        }
    }
}

std::variant<DecodedMessage, DecodeError> DecodeAndNormalize(const std::string_view bytes, const osi::OsiMessageType type, osi::MessageArenaPool& pool, VersionCheck& version_check,
                                                             report::Reporter& reporter, const std::string& source) {
    auto decoded = Decode(bytes, type, pool);
    if (const auto* message = std::get_if<DecodedMessage>(&decoded)) {
        CheckVersionIfPending(*message->sensor_data, type, version_check, reporter, source);
    }
    return decoded;
}

}  // namespace vecosim::net
