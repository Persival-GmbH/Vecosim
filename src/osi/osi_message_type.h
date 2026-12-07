// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_OSI_OSI_MESSAGE_TYPE_H_
#define VECOSIM_OSI_OSI_MESSAGE_TYPE_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vecosim::osi {

/**
 * @brief OSI top-level message types.
 *
 * Only GroundTruth, SensorView and SensorData can be displayed (see IsDisplayable()); the other types can be
 * exchanged between FMUs and recorded by the trace writer. The values of the first three are stored in the
 * settings and must not change.
 */
enum class OsiMessageType : std::uint8_t {
    kGroundTruth,              ///< osi3::GroundTruth
    kSensorView,               ///< osi3::SensorView
    kSensorData,               ///< osi3::SensorData
    kSensorViewConfiguration,  ///< osi3::SensorViewConfiguration
    kTrafficCommand,           ///< osi3::TrafficCommand
    kTrafficCommandUpdate,     ///< osi3::TrafficCommandUpdate
    kTrafficUpdate,            ///< osi3::TrafficUpdate
    kMotionRequest,            ///< osi3::MotionRequest
    kStreamingUpdate,          ///< osi3::StreamingUpdate
    kHostVehicleData,          ///< osi3::HostVehicleData
};

/// Every message type, in the order of the enumeration.
inline constexpr std::array kAllOsiMessageTypes {
    OsiMessageType::kGroundTruth,     OsiMessageType::kSensorView,           OsiMessageType::kSensorData,    OsiMessageType::kSensorViewConfiguration,
    OsiMessageType::kTrafficCommand,  OsiMessageType::kTrafficCommandUpdate, OsiMessageType::kTrafficUpdate, OsiMessageType::kMotionRequest,
    OsiMessageType::kStreamingUpdate, OsiMessageType::kHostVehicleData};

/**
 * @brief Returns the OSI message name, e.g. "SensorView".
 * @param type The message type.
 * @return The message name.
 */
constexpr std::string_view ToString(const OsiMessageType type) {
    switch (type) {
        case OsiMessageType::kGroundTruth:
            return "GroundTruth";
        case OsiMessageType::kSensorView:
            return "SensorView";
        case OsiMessageType::kSensorData:
            return "SensorData";
        case OsiMessageType::kSensorViewConfiguration:
            return "SensorViewConfiguration";
        case OsiMessageType::kTrafficCommand:
            return "TrafficCommand";
        case OsiMessageType::kTrafficCommandUpdate:
            return "TrafficCommandUpdate";
        case OsiMessageType::kTrafficUpdate:
            return "TrafficUpdate";
        case OsiMessageType::kMotionRequest:
            return "MotionRequest";
        case OsiMessageType::kStreamingUpdate:
            return "StreamingUpdate";
        case OsiMessageType::kHostVehicleData:
            return "HostVehicleData";
    }
    return "Unknown";
}

/**
 * @brief Returns the abbreviation of the OSI trace file naming convention, e.g. "sv".
 * @param type The message type.
 * @return The abbreviation.
 */
constexpr std::string_view ShortName(const OsiMessageType type) {
    switch (type) {
        case OsiMessageType::kGroundTruth:
            return "gt";
        case OsiMessageType::kSensorView:
            return "sv";
        case OsiMessageType::kSensorData:
            return "sd";
        case OsiMessageType::kSensorViewConfiguration:
            return "svc";
        case OsiMessageType::kTrafficCommand:
            return "tc";
        case OsiMessageType::kTrafficCommandUpdate:
            return "tcu";
        case OsiMessageType::kTrafficUpdate:
            return "tu";
        case OsiMessageType::kMotionRequest:
            return "mr";
        case OsiMessageType::kStreamingUpdate:
            return "su";
        case OsiMessageType::kHostVehicleData:
            return "hvd";
    }
    return "";
}

/**
 * @brief Finds a message type by its OSI message name, e.g. "TrafficUpdate".
 * @param name The message name; case matters.
 * @return The type, or no value for an unknown name.
 */
constexpr std::optional<OsiMessageType> MessageTypeFromName(const std::string_view name) {
    for (const OsiMessageType type : kAllOsiMessageTypes) {
        if (ToString(type) == name) {
            return type;
        }
    }
    return std::nullopt;
}

/**
 * @brief Finds a message type by its trace file abbreviation, e.g. "tu".
 * @param short_name The abbreviation.
 * @return The type, or no value for an unknown abbreviation.
 */
constexpr std::optional<OsiMessageType> MessageTypeFromShortName(const std::string_view short_name) {
    for (const OsiMessageType type : kAllOsiMessageTypes) {
        if (ShortName(type) == short_name) {
            return type;
        }
    }
    return std::nullopt;
}

/**
 * @brief Tells whether Vecosim can display messages of a type: GroundTruth, SensorView and SensorData.
 * @param type The message type.
 * @return True for the displayable types.
 */
constexpr bool IsDisplayable(const OsiMessageType type) {
    return type == OsiMessageType::kGroundTruth || type == OsiMessageType::kSensorView || type == OsiMessageType::kSensorData;
}

}  // namespace vecosim::osi

#endif  // VECOSIM_OSI_OSI_MESSAGE_TYPE_H_
