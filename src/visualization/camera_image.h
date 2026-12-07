// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_CAMERA_IMAGE_H_
#define VECOSIM_VISUALIZATION_CAMERA_IMAGE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"

#include "report/report.h"

namespace vecosim::visualization {

/// Largest image DecodeCameraView() decodes, in pixels; larger sizes are reported instead of allocating their memory.
constexpr std::uint64_t kMaximumCameraImagePixels = 100'000'000;

/**
 * @brief A decoded camera image: 8-bit RGB, three bytes per pixel, rows from top to bottom, pixels from left
 * to right, no padding between rows.
 */
struct CameraImage {
    std::uint32_t width = 0;        ///< Width in pixels.
    std::uint32_t height = 0;       ///< Height in pixels.
    std::vector<std::uint8_t> rgb;  ///< width * height * 3 bytes.
};

/**
 * @brief Identifies a camera: its stream and its sensor ID; cameras of different streams of a live run with the same
 * sensor ID are different cameras.
 */
struct CameraId {
    std::string stream;           ///< The producer of a live stream (data::StreamInfo::producer); empty for a trace or a TCP connection.
    std::uint64_t sensor_id = 0;  ///< view_configuration.sensor_id.

    /// Equality.
    bool operator==(const CameraId& other) const { return stream == other.stream && sensor_id == other.sensor_id; }

    /// Inequality.
    bool operator!=(const CameraId& other) const { return !(*this == other); }

    /// Orders by stream first, so that the cameras of a stream are listed together.
    bool operator<(const CameraId& other) const { return stream != other.stream ? stream < other.stream : sensor_id < other.sensor_id; }
};

/**
 * @brief One camera of a frame, decoded for the camera image window.
 */
struct CameraView {
    std::string stream;                     ///< The producer of a live stream; empty for a trace or a TCP connection. Set by the caller.
    std::uint64_t sensor_id = 0;            ///< view_configuration.sensor_id; 0 if not set.
    std::uint32_t width = 0;                ///< view_configuration.number_of_pixels_horizontal.
    std::uint32_t height = 0;               ///< view_configuration.number_of_pixels_vertical.
    std::string channel_format;             ///< Name of the decoded channel format (ChannelFormatName()), or "Unsupported Channel Format".
    std::optional<CameraImage> image;       ///< The image; no value if it could not be decoded.
    std::optional<report::Report> problem;  ///< Why the image could not be decoded; no value if it was decoded.
};

/**
 * @brief Returns the name of an OSI channel format without the "CHANNEL_FORMAT_" prefix, e.g. "RGB_U8_LIN".
 * @param channel_format A value of osi3::CameraSensorViewConfiguration::ChannelFormat; any int is accepted.
 * @return The name, or "CHANNEL_FORMAT_OTHER" for values OSI does not define.
 */
std::string ChannelFormatName(int channel_format);

/**
 * @brief Returns whether a channel format can be decoded: MONO_U8_LIN, MONO_U16_LIN, RGB_U8_LIN and RGB_U16_LIN.
 * @param channel_format A value of osi3::CameraSensorViewConfiguration::ChannelFormat.
 * @return True if DecodeCameraView() supports it.
 */
bool IsSupportedChannelFormat(int channel_format);

/**
 * @brief Returns the report source of a camera, e.g. "Camera 2".
 * @param sensor_id The sensor ID of the camera.
 * @return The source.
 */
std::string CameraReportSource(std::uint64_t sensor_id);

/**
 * @brief Decodes the image of a camera sensor view.
 *
 * The first supported format in view_configuration.channel_format is used (the field is repeated). 16-bit values are
 * read little-endian and scaled to 8 bits (value * 255 / 65535); mono images become gray RGB. The pixel orders
 * PIXEL_ORDER_DEFAULT, PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM and PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP are mirrored back to
 * left-to-right, top-to-bottom. Bytes beyond the size of the image are ignored.
 *
 * Problems (a missing view configuration, no or only unsupported channel formats, a zero or too large image size
 * (kMaximumCameraImagePixels), missing or too
 * little image data, an unsupported pixel order) leave the image empty and are described by a warning with the source
 * CameraReportSource(). The warning does not depend on the frame, so the Reporter counts its repeats.
 *
 * @param camera_sensor_view The camera sensor view.
 * @return The decoded camera.
 */
CameraView DecodeCameraView(const osi3::CameraSensorView& camera_sensor_view);

/**
 * @brief Returns the cameras of a frame, in the order of `sensor_view[0].camera_sensor_view[]`, without decoding them.
 * @param sensor_data A normalized frame.
 * @return The sensor IDs (view_configuration.sensor_id, 0 if not set); empty if the frame has no SensorView.
 */
std::vector<std::uint64_t> CameraSensorIds(const osi3::SensorData& sensor_data);

/**
 * @brief Decodes the cameras of a frame whose sensor IDs are in a list.
 * @param sensor_data A normalized frame; its cameras are in `sensor_view[0].camera_sensor_view[]`.
 * @param sensor_ids The cameras to decode.
 * @return The decoded cameras in the order of the frame; a sensor ID that appears more than once is decoded once.
 */
std::vector<CameraView> DecodeCameraViews(const osi3::SensorData& sensor_data, const std::vector<std::uint64_t>& sensor_ids);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_CAMERA_IMAGE_H_
