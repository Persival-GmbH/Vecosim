// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_POINT_CLOUD_STYLE_H_
#define VECOSIM_VISUALIZATION_POINT_CLOUD_STYLE_H_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::visualization {

/// The kinds of sensor point clouds, in the order their sections are listed in the left menu.
enum class PointCloudKind : std::uint8_t {
    kLidarDetection,   ///< `SensorData.feature_data.lidar_sensor[].detection`.
    kRadarDetection,   ///< `SensorData.feature_data.radar_sensor[].detection`.
    kLidarReflection,  ///< `SensorData.sensor_view[0].lidar_sensor_view[].reflection`.
    kRadarReflection,  ///< `SensorData.sensor_view[0].radar_sensor_view[].reflection`.
};

/// The last PointCloudKind, e.g. to validate stored values.
constexpr PointCloudKind kLastPointCloudKind = PointCloudKind::kRadarReflection;

/**
 * @brief Identifies the point cloud of one sensor: its stream, its kind and its OSI sensor ID.
 *
 * Detections and reflections of the same sensor are different point clouds with their own settings. Sensors with the
 * same ID in different streams of a live run are different point clouds as well.
 */
struct PointCloudId {
    PointCloudKind kind = PointCloudKind::kLidarDetection;  ///< Kind of the point cloud.
    std::uint64_t sensor_id = 0;                            ///< `sensor_id` of the sensor (header or view configuration).

    /// The producer of the stream in a live run (data::StreamInfo::producer); empty for a trace or a TCP connection.
    std::string stream;

    /// Equality.
    bool operator==(const PointCloudId& other) const { return stream == other.stream && kind == other.kind && sensor_id == other.sensor_id; }

    /// Inequality.
    bool operator!=(const PointCloudId& other) const { return !(*this == other); }

    /// Order of the left menu: by stream first, so that the sensors of a stream are listed together, then by kind and
    /// sensor ID.
    bool operator<(const PointCloudId& other) const {
        if (stream != other.stream) {
            return stream < other.stream;
        }
        return kind != other.kind ? kind < other.kind : sensor_id < other.sensor_id;
    }
};

/// The value a point is colored by, the "Color channel:" of a sensor section.
enum class PointChannel : std::uint8_t {
    kSensorId,        ///< One solid color for all points of the sensor.
    kIntensity,       ///< Lidar detection intensity, in percent.
    kReflectivity,    ///< Lidar detection reflectivity.
    kObjectId,        ///< The ground truth object that caused the point; a distinct color per object.
    kRadialVelocity,  ///< Relative radial velocity of a detection, in m/s.
    kRcs,             ///< Radar cross section of a radar detection, in dBm².
    kSignalStrength,  ///< Signal strength of a reflection, in dB.
    kTimeOfFlight,    ///< Time of flight of a reflection, in nanoseconds.
    kDopplerShift,    ///< Doppler shift of a reflection, in MHz (lidar) or kHz (radar).
};

/// The last PointChannel, e.g. to validate stored values.
constexpr PointChannel kLastPointChannel = PointChannel::kDopplerShift;

/// Shape of the points on screen, in the order of the "Shape:" choice.
enum class PointShape : std::uint8_t {
    kCircle,  ///< Filled circle.
    kRing,    ///< Ring.
    kRose,    ///< Five-petal rose.
    kSquare,  ///< Filled square.
    kStar,    ///< Rounded five-pointed star.
};

/// The last PointShape, e.g. to validate stored values.
constexpr PointShape kLastPointShape = PointShape::kStar;

/// Smallest point size in pixels.
constexpr float kMinimumPointSize = 0.1F;
/// Largest point size in pixels.
constexpr float kMaximumPointSize = 100.0F;

/**
 * @brief The user's value range of a color channel; a missing bound is "auto": the smallest or largest value of the
 * shown message.
 */
struct RangeSetting {
    std::optional<double> minimum;  ///< Value drawn with the first colormap color, or auto.
    std::optional<double> maximum;  ///< Value drawn with the last colormap color, or auto.

    /// Equality.
    bool operator==(const RangeSetting& other) const { return minimum == other.minimum && maximum == other.maximum; }

    /// Inequality.
    bool operator!=(const RangeSetting& other) const { return !(*this == other); }
};

/**
 * @brief How the point cloud of one sensor is drawn, as set in its section of the left menu.
 */
struct PointCloudStyle {
    bool visible = true;                              ///< "Show detections" / "Show reflections".
    PointChannel channel = PointChannel::kIntensity;  ///< Color channel; one of ChannelsOf() the kind.
    glm::vec3 color {1.0F};                           ///< Display color for PointChannel::kSensorId, RGB 0 to 1.
    float size_pixels = 5.0F;                         ///< Point size in logical pixels, kMinimumPointSize to kMaximumPointSize.
    PointShape shape = PointShape::kCircle;           ///< Point shape.
    std::map<PointChannel, RangeSetting> ranges;      ///< Value ranges by channel; a missing entry is auto.

    /**
     * @param channel A channel.
     * @return The value range of the channel; auto if none is set.
     */
    [[nodiscard]] RangeSetting RangeOf(PointChannel channel) const;

    /// Equality.
    bool operator==(const PointCloudStyle& other) const;

    /// Inequality.
    bool operator!=(const PointCloudStyle& other) const { return !(*this == other); }
};

/**
 * @param kind A point cloud kind.
 * @return The color channels of the kind, in the order of the "Color channel:" choice:
 * - lidar detections: Sensor ID, Intensity, Reflectivity, Object ID, Rel. radial velocity;
 * - radar detections: Sensor ID, RCS, Object ID, Rel. radial velocity;
 * - lidar reflections: Signal strength, Time of flight, Doppler shift, Object ID;
 * - radar reflections: Signal strength, Time of flight, Doppler shift.
 */
const std::vector<PointChannel>& ChannelsOf(PointCloudKind kind);

/**
 * @param kind A point cloud kind.
 * @param channel A channel.
 * @return True if the kind offers the channel.
 */
bool HasChannel(PointCloudKind kind, PointChannel channel);

/**
 * @param kind A point cloud kind.
 * @return The channel selected until the user chooses another: the first one that is not Sensor ID.
 */
PointChannel DefaultChannel(PointCloudKind kind);

/**
 * @param channel A channel.
 * @return Its name in the "Color channel:" choice, e.g. "Rel. radial velocity".
 */
std::string ChannelName(PointChannel channel);

/**
 * @param channel A channel.
 * @return True if the channel maps values to the colormap with a value range; false for Sensor ID and Object ID.
 */
bool UsesValueRange(PointChannel channel);

/**
 * @param shape A shape.
 * @return Its name in the "Shape:" choice, e.g. "Circle".
 */
std::string ShapeName(PointShape shape);

/**
 * @param kind A point cloud kind.
 * @return True for detections, false for reflections.
 */
bool IsDetection(PointCloudKind kind);

/**
 * @param id A point cloud.
 * @return The title of its section in the left menu, e.g. "Lidar detection 3" or "Radar reflection 1".
 */
std::string SectionTitle(const PointCloudId& id);

/**
 * @param kind A point cloud kind.
 * @return The style a sensor gets until the user changes it: visible, the DefaultChannel(), white, 5 pixels, circles,
 * auto value ranges.
 */
PointCloudStyle DefaultStyle(PointCloudKind kind);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_POINT_CLOUD_STYLE_H_
