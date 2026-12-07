// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/camera_image.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <set>
#include <utility>

namespace vecosim::visualization {

namespace {

using Configuration = osi3::CameraSensorViewConfiguration;

constexpr std::size_t kRgbChannels = 3;
constexpr unsigned int kMaximum8Bit = 255U;
constexpr unsigned int kMaximum16Bit = 65535U;
constexpr unsigned int kBitsPerByte = 8U;
const std::string kUnsupportedChannelFormat = "Unsupported Channel Format";
const std::string kSupportedFormatsHint =
    "Use one of the channel formats CHANNEL_FORMAT_MONO_U8_LIN, CHANNEL_FORMAT_MONO_U16_LIN, CHANNEL_FORMAT_RGB_U8_LIN or CHANNEL_FORMAT_RGB_U16_LIN.";

/// Layout of a supported channel format.
struct PixelFormat {
    std::size_t channels = 1;         ///< 1 for mono, 3 for RGB.
    std::size_t bytes_per_value = 1;  ///< 1 for U8, 2 for U16.
};

PixelFormat PixelFormatOf(const int channel_format) {
    switch (channel_format) {
        case Configuration::CHANNEL_FORMAT_MONO_U16_LIN:
            return PixelFormat {1, 2};
        case Configuration::CHANNEL_FORMAT_RGB_U8_LIN:
            return PixelFormat {kRgbChannels, 1};
        case Configuration::CHANNEL_FORMAT_RGB_U16_LIN:
            return PixelFormat {kRgbChannels, 2};
        default:
            return PixelFormat {1, 1};
    }
}

/// Reads one channel value at a byte offset and scales it to 8 bits.
std::uint8_t ReadValue(const std::string& data, const std::size_t offset, const std::size_t bytes_per_value) {
    const auto low = static_cast<unsigned char>(data[offset]);
    if (bytes_per_value == 1) {
        return low;
    }
    // Little-endian, read byte-wise: independent of the host byte order and of the alignment of the buffer.
    const auto high = static_cast<unsigned char>(data[offset + 1]);
    const unsigned int value = static_cast<unsigned int>(low) | (static_cast<unsigned int>(high) << kBitsPerByte);
    return static_cast<std::uint8_t>((value * kMaximum8Bit) / kMaximum16Bit);
}

/// Copies the pixels into image, mirroring them back to left-to-right, top-to-bottom.
void ConvertPixels(const std::string& data, const PixelFormat format, const bool right_to_left, const bool bottom_to_top, CameraImage& image) {
    const std::size_t width = image.width;
    const std::size_t height = image.height;
    const std::size_t pixel_bytes = format.channels * format.bytes_per_value;
    if (format.channels == kRgbChannels && format.bytes_per_value == 1 && !right_to_left && !bottom_to_top) {
        std::memcpy(image.rgb.data(), data.data(), image.rgb.size());
        return;
    }
    for (std::size_t y = 0; y < height; ++y) {
        const std::size_t source_row = bottom_to_top ? height - 1 - y : y;
        std::uint8_t* target = image.rgb.data() + (y * width * kRgbChannels);
        for (std::size_t x = 0; x < width; ++x) {
            const std::size_t source_column = right_to_left ? width - 1 - x : x;
            const std::size_t offset = ((source_row * width) + source_column) * pixel_bytes;
            for (std::size_t channel = 0; channel < kRgbChannels; ++channel) {
                const std::size_t source_channel = format.channels == kRgbChannels ? channel : 0;
                target[(x * kRgbChannels) + channel] = ReadValue(data, offset + (source_channel * format.bytes_per_value), format.bytes_per_value);
            }
        }
    }
}

report::Report Problem(const std::uint64_t sensor_id, std::string message, std::string hint) {
    return report::Report {report::Severity::kWarning, CameraReportSource(sensor_id), std::move(message), std::move(hint)};
}

std::string JoinedFormatNames(const Configuration& configuration) {
    std::string names;
    for (const int format : configuration.channel_format()) {
        names += (names.empty() ? "" : ", ") + ChannelFormatName(format);
    }
    return names;
}

/// The first supported format of the configuration, or no value.
std::optional<int> ChosenFormat(const Configuration& configuration) {
    const auto& formats = configuration.channel_format();
    const auto found = std::find_if(formats.begin(), formats.end(), [](const int format) { return IsSupportedChannelFormat(format); });
    return found == formats.end() ? std::nullopt : std::optional<int>(*found);
}

/// Checks everything but the image data; returns the problem or no value.
std::optional<report::Report> ConfigurationProblem(const osi3::CameraSensorView& view, const std::uint64_t sensor_id) {
    if (!view.has_view_configuration()) {
        return Problem(sensor_id, "The camera sensor view has no view_configuration, so its image cannot be shown.",
                       "Set view_configuration with the image size, the channel format and the sensor ID.");
    }
    const Configuration& configuration = view.view_configuration();
    if (configuration.channel_format_size() == 0) {
        return Problem(sensor_id, "The camera has no channel format, so its image cannot be shown.", "Set view_configuration.channel_format. " + kSupportedFormatsHint);
    }
    if (!ChosenFormat(configuration)) {
        return Problem(sensor_id, "The image cannot be shown: its channel formats are not supported: " + JoinedFormatNames(configuration) + ".", kSupportedFormatsHint);
    }
    if (configuration.number_of_pixels_horizontal() == 0 || configuration.number_of_pixels_vertical() == 0) {
        return Problem(
            sensor_id,
            "The image size " + std::to_string(configuration.number_of_pixels_horizontal()) + " x " + std::to_string(configuration.number_of_pixels_vertical()) + " is invalid.",
            "Set view_configuration.number_of_pixels_horizontal and number_of_pixels_vertical to the size of the image.");
    }
    if (static_cast<std::uint64_t>(configuration.number_of_pixels_horizontal()) * configuration.number_of_pixels_vertical() > kMaximumCameraImagePixels) {
        return Problem(sensor_id,
                       "The image size " + std::to_string(configuration.number_of_pixels_horizontal()) + " x " + std::to_string(configuration.number_of_pixels_vertical()) +
                           " is too large to be shown (more than " + std::to_string(kMaximumCameraImagePixels) + " pixels).",
                       "Check view_configuration.number_of_pixels_horizontal and number_of_pixels_vertical.");
    }
    const auto order = configuration.pixel_order();
    if (order != Configuration::PIXEL_ORDER_DEFAULT && order != Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM && order != Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP) {
        return Problem(sensor_id, "The pixel order " + std::string(order == Configuration::PIXEL_ORDER_OTHER ? "PIXEL_ORDER_OTHER" : std::to_string(order)) + " is not supported.",
                       "Use PIXEL_ORDER_DEFAULT, PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM or PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP.");
    }
    return std::nullopt;
}

/// Checks the size of the image data; returns the problem or no value.
std::optional<report::Report> DataSizeProblem(const osi3::CameraSensorView& view, const std::uint64_t sensor_id, const int format) {
    const Configuration& configuration = view.view_configuration();
    const PixelFormat pixel_format = PixelFormatOf(format);
    const std::size_t pixel_bytes = pixel_format.channels * pixel_format.bytes_per_value;
    const std::uint64_t pixels = static_cast<std::uint64_t>(configuration.number_of_pixels_horizontal()) * configuration.number_of_pixels_vertical();
    const std::string size = std::to_string(configuration.number_of_pixels_horizontal()) + " x " + std::to_string(configuration.number_of_pixels_vertical());
    if (view.image_data().empty()) {
        return Problem(sensor_id, "The camera sensor view has no image_data.", "Fill image_data with the " + size + " pixels of the image in " + ChannelFormatName(format) + ".");
    }
    // Compared by division, so that no product of the sizes can overflow.
    if (pixels > view.image_data().size() / pixel_bytes) {
        const bool fits = pixels <= std::numeric_limits<std::uint64_t>::max() / pixel_bytes;
        return Problem(
            sensor_id,
            "The image_data is too short for " + size + " pixels in " + ChannelFormatName(format) + (fits ? " (" + std::to_string(pixels * pixel_bytes) + " bytes)." : "."),
            "Check view_configuration.number_of_pixels_horizontal, number_of_pixels_vertical and channel_format against the image_data.");
    }
    return std::nullopt;
}

}  // namespace

std::string ChannelFormatName(const int channel_format) {
    switch (channel_format) {
        case Configuration::CHANNEL_FORMAT_UNKNOWN:
            return "CHANNEL_FORMAT_UNKNOWN";
        case Configuration::CHANNEL_FORMAT_OTHER:
            return "CHANNEL_FORMAT_OTHER";
        default:
            break;
    }
    if (!Configuration::ChannelFormat_IsValid(channel_format)) {
        return "CHANNEL_FORMAT_OTHER";
    }
    const std::string& name = Configuration::ChannelFormat_Name(static_cast<Configuration::ChannelFormat>(channel_format));
    const std::string prefix = "CHANNEL_FORMAT_";
    return name.compare(0, prefix.size(), prefix) == 0 ? name.substr(prefix.size()) : name;
}

bool IsSupportedChannelFormat(const int channel_format) {
    return channel_format == Configuration::CHANNEL_FORMAT_MONO_U8_LIN || channel_format == Configuration::CHANNEL_FORMAT_MONO_U16_LIN ||
           channel_format == Configuration::CHANNEL_FORMAT_RGB_U8_LIN || channel_format == Configuration::CHANNEL_FORMAT_RGB_U16_LIN;
}

std::string CameraReportSource(const std::uint64_t sensor_id) { return "Camera " + std::to_string(sensor_id); }

CameraView DecodeCameraView(const osi3::CameraSensorView& camera_sensor_view) {
    const Configuration& configuration = camera_sensor_view.view_configuration();
    CameraView view;
    view.sensor_id = configuration.sensor_id().value();
    view.width = configuration.number_of_pixels_horizontal();
    view.height = configuration.number_of_pixels_vertical();
    const std::optional<int> format = ChosenFormat(configuration);
    view.channel_format = format ? ChannelFormatName(*format) : kUnsupportedChannelFormat;

    view.problem = ConfigurationProblem(camera_sensor_view, view.sensor_id);
    // Without a configuration problem there is a supported format; checked again for the reader and the analyzer.
    if (view.problem || !format) {
        return view;
    }
    view.problem = DataSizeProblem(camera_sensor_view, view.sensor_id, *format);
    if (view.problem) {
        return view;
    }

    CameraImage image;
    image.width = view.width;
    image.height = view.height;
    image.rgb.resize(static_cast<std::size_t>(image.width) * image.height * kRgbChannels);
    const auto order = configuration.pixel_order();
    ConvertPixels(camera_sensor_view.image_data(), PixelFormatOf(*format), order == Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM,
                  order == Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP, image);
    view.image = std::move(image);
    return view;
}

std::vector<std::uint64_t> CameraSensorIds(const osi3::SensorData& sensor_data) {
    std::vector<std::uint64_t> ids;
    if (sensor_data.sensor_view_size() == 0) {
        return ids;
    }
    for (const auto& camera : sensor_data.sensor_view(0).camera_sensor_view()) {
        ids.push_back(camera.view_configuration().sensor_id().value());
    }
    return ids;
}

std::vector<CameraView> DecodeCameraViews(const osi3::SensorData& sensor_data, const std::vector<std::uint64_t>& sensor_ids) {
    std::vector<CameraView> views;
    if (sensor_data.sensor_view_size() == 0) {
        return views;
    }
    std::set<std::uint64_t> decoded;
    for (const auto& camera : sensor_data.sensor_view(0).camera_sensor_view()) {
        const std::uint64_t id = camera.view_configuration().sensor_id().value();
        if (std::find(sensor_ids.begin(), sensor_ids.end(), id) == sensor_ids.end() || !decoded.insert(id).second) {
            continue;
        }
        views.push_back(DecodeCameraView(camera));
    }
    return views;
}

}  // namespace vecosim::visualization
