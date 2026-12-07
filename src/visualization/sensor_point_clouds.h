// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SENSOR_POINT_CLOUDS_H_
#define VECOSIM_VISUALIZATION_SENSOR_POINT_CLOUDS_H_

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"
#include <glm/glm.hpp>

#include "report/report.h"
#include "visualization/point_cloud_style.h"

namespace vecosim::visualization {

/// Speed of light in m/s, to turn the time of flight of a reflection into its distance.
constexpr double kSpeedOfLight = 299792458.0;

/**
 * @brief Smallest and largest value of a channel in one message; empty (minimum > maximum) without finite values.
 */
struct ChannelExtent {
    double minimum = std::numeric_limits<double>::infinity();   ///< Smallest finite value.
    double maximum = -std::numeric_limits<double>::infinity();  ///< Largest finite value.

    /// @return True if no finite value was seen.
    [[nodiscard]] bool IsEmpty() const { return minimum > maximum; }

    /**
     * @brief Widens the extent to include a value; non-finite values are ignored.
     * @param value The value.
     */
    void Include(double value);
};

/**
 * @brief The points of one sensor in one message, in the sensor frame, with their values per color channel.
 */
struct SensorPointCloud {
    PointCloudId id;  ///< Kind and sensor ID.

    /// Transform from the physical sensor frame (x forward, y left, z up at the mounting position) to the world.
    glm::mat4 sensor_to_world {1.0F};

    /// Points in the sensor frame, in meters. Shared, so that the renderer uploads them once per message.
    std::shared_ptr<const std::vector<glm::vec3>> positions;

    /// One value per point for every channel of the kind that uses a value range (UsesValueRange()), in the units of
    /// PointChannel; for PointChannel::kObjectId the index into scene::SceneStyle::kDistinctColors (object ID modulo
    /// their count). Shared, so that switching the channel uploads only the values.
    std::map<PointChannel, std::shared_ptr<const std::vector<float>>> values;

    /// Smallest and largest value per channel that uses a value range, for the auto ranges.
    std::map<PointChannel, ChannelExtent> extents;

    /// The exact object ID of each point, for kinds that offer PointChannel::kObjectId; empty otherwise.
    std::vector<std::uint64_t> object_ids;
};

/**
 * @brief The point clouds of a message and the problems found reading them.
 */
struct PointCloudExtraction {
    std::vector<SensorPointCloud> clouds;  ///< In the order of PointCloudId; several sensors may share an ID.
    std::vector<report::Report> problems;  ///< Warnings about reflections that cannot be placed.
};

/**
 * @brief Transform from a sensor frame to the world.
 *
 * The sensor is mounted on the host vehicle relative to its reference point, the rear axle center: the chain is sensor
 * point -> mounting pose -> vehicle frame (position + R_vehicle * bbcenter_to_rear) -> world, see SensorFrame().
 * Without host vehicle the vehicle frame is the world frame.
 *
 * @param mounting_position Mounting position of the sensor relative to the vehicle reference point.
 * @param host The host vehicle, or nullptr.
 * @return The transform.
 */
glm::mat4 SensorToWorldMatrix(const osi3::MountingPosition& mounting_position, const osi3::MovingObject* host);

/**
 * @brief Converts a spherical position of a detection to cartesian coordinates, in double precision.
 * @param distance Distance in meters.
 * @param azimuth Azimuth in radians, counterclockwise from x towards y.
 * @param elevation Elevation in radians, from the x-y plane towards z.
 * @return (d cos(az) cos(el), d sin(az) cos(el), d sin(el)).
 */
glm::dvec3 SphericalToCartesian(double distance, double azimuth, double elevation);

/**
 * @param view A lidar sensor view.
 * @return True if its reflections can be placed and identified: it has a view configuration with mounting position
 * and sensor ID.
 */
bool IsValidSensorView(const osi3::LidarSensorView& view);

/**
 * @param view A radar sensor view.
 * @return True if its reflections can be placed and identified: it has a view configuration with mounting position
 * and sensor ID.
 */
bool IsValidSensorView(const osi3::RadarSensorView& view);

/**
 * @brief Lists the point clouds of a message for the sensor sections of the left menu, without reading the points.
 *
 * Detections: every lidar and radar sensor of `feature_data`. Reflections: the valid lidar and radar sensor views of the
 * first sensor view that carry reflections, so that their sections appear once reflections arrive.
 *
 * @param sensor_data The message.
 * @param stream The producer of a live stream (PointCloudId::stream); empty for a trace or a TCP connection.
 * @return The point clouds, sorted and without duplicates.
 */
std::vector<PointCloudId> PointCloudIdsOf(const osi3::SensorData& sensor_data, const std::string& stream = {});

/**
 * @param sensor_data The message.
 * @return True if the first sensor view has camera sensor views.
 */
bool HasCameraSensorViews(const osi3::SensorData& sensor_data);

/**
 * @brief Reads the lidar and radar detections and reflections of a message.
 *
 * - Detections (`feature_data.lidar_sensor[]`, `radar_sensor[]`) are spherical positions in the sensor frame of
 *   `header.mounting_position`.
 * - Lidar reflections (`sensor_view[0].lidar_sensor_view[]`) lie at view_configuration.directions[i] times the distance
 *   c * time_of_flight / 2; they are only placed if there are as many directions as reflections, otherwise a warning is
 *   reported for the sensor.
 * - Radar reflections (`sensor_view[0].radar_sensor_view[]`) lie at the distance c * time_of_flight / 2 in the
 *   direction of their source angles.
 * - Sensor views without view configuration, mounting position or sensor ID are skipped; if they carry reflections, a
 *   warning is reported.
 * - Sensors of one kind that share a sensor ID are drawn with the same style; a warning is reported for them.
 *
 * Each cloud is placed with SensorToWorldMatrix() relative to the host vehicle of the ground truth. Only the first
 * sensor view is read. The warnings are identical for every frame with the same problem, so that the Reporter counts
 * their repeats.
 *
 * @param sensor_data The message.
 * @return The clouds, sorted by PointCloudId, and the problems.
 */
PointCloudExtraction ExtractPointClouds(const osi3::SensorData& sensor_data);

/**
 * @brief Reads the lidar and radar detections and reflections of a message of one stream, placed on a given host
 * vehicle: the host vehicle of the ground-truth source, which carries the sensors of every stream.
 *
 * As ExtractPointClouds(const osi3::SensorData&), but the clouds carry the stream in their PointCloudId, so that sensors
 * with the same ID in different streams do not collide, and the problems name the stream in their source.
 *
 * @param sensor_data The message.
 * @param host The host vehicle the sensors are mounted on, or nullptr (the mounting poses are then world poses).
 * @param stream The producer of a live stream (PointCloudId::stream); empty for a trace or a TCP connection.
 * @return The clouds, sorted by PointCloudId, and the problems.
 */
PointCloudExtraction ExtractPointClouds(const osi3::SensorData& sensor_data, const osi3::MovingObject* host, const std::string& stream);

/**
 * @brief A value range of the colormap.
 */
struct ValueRange {
    double minimum = 0.0;  ///< Value drawn red.
    double maximum = 0.0;  ///< Value drawn violet.
};

/**
 * @brief The range a channel is drawn with: the user's bounds, with auto bounds taken from the message.
 * @param extent The values of the message; auto bounds of an empty extent are 0.
 * @param setting The user's bounds.
 * @return The range; minimum may equal or exceed maximum.
 */
ValueRange EffectiveRange(const ChannelExtent& extent, const RangeSetting& setting);

/**
 * @brief Linear map from a value to its colormap position t = value * scale + offset (0 = minimum, 1 = maximum).
 */
struct ColormapMapping {
    float scale = 0.0F;   ///< Factor of the value.
    float offset = 0.5F;  ///< Added after scaling.
};

/**
 * @brief The colormap mapping of a range.
 *
 * An empty or inverted range (maximum <= minimum, e.g. all values equal) maps every value to the middle of the
 * colormap instead of dividing by zero.
 *
 * @param range The range.
 * @return The mapping.
 */
ColormapMapping MapToColormap(const ValueRange& range);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SENSOR_POINT_CLOUDS_H_
