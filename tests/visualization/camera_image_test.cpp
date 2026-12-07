// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/camera_image.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace vecosim::visualization {

namespace {

using Configuration = osi3::CameraSensorViewConfiguration;
using testing::HasSubstr;

constexpr unsigned int kMaximum16Bit = 65535U;
constexpr unsigned int kMaximum8Bit = 255U;
constexpr unsigned int kByteMask = 0xFFU;
constexpr unsigned int kBitsPerByte = 8U;

std::string Bytes(const std::initializer_list<unsigned int> bytes) {
    std::string buffer;
    for (const unsigned int byte : bytes) {
        buffer.push_back(static_cast<char>(byte));
    }
    return buffer;
}

// 16-bit values, little-endian.
std::string Values16(const std::initializer_list<unsigned int> values) {
    std::string buffer;
    for (const unsigned int value : values) {
        buffer.push_back(static_cast<char>(value & kByteMask));
        buffer.push_back(static_cast<char>((value >> kBitsPerByte) & kByteMask));
    }
    return buffer;
}

std::uint8_t Scaled(const unsigned int value) { return static_cast<std::uint8_t>((value * kMaximum8Bit) / kMaximum16Bit); }

std::vector<std::uint8_t> Gray(const std::initializer_list<unsigned int> values) {
    std::vector<std::uint8_t> rgb;
    for (const unsigned int value : values) {
        rgb.insert(rgb.end(), 3, static_cast<std::uint8_t>(value));
    }
    return rgb;
}

std::vector<std::uint8_t> Rgb(const std::initializer_list<unsigned int> values) {
    std::vector<std::uint8_t> rgb;
    for (const unsigned int value : values) {
        rgb.push_back(static_cast<std::uint8_t>(value));
    }
    return rgb;
}

osi3::CameraSensorView Camera(const std::uint64_t id, const int width, const int height, const Configuration::ChannelFormat format, std::string data,
                              const Configuration::PixelOrder order = Configuration::PIXEL_ORDER_DEFAULT) {
    osi3::CameraSensorView view;
    auto* configuration = view.mutable_view_configuration();
    configuration->mutable_sensor_id()->set_value(id);
    configuration->set_number_of_pixels_horizontal(static_cast<std::uint32_t>(width));
    configuration->set_number_of_pixels_vertical(static_cast<std::uint32_t>(height));
    configuration->add_channel_format(format);
    configuration->set_pixel_order(order);
    view.set_image_data(std::move(data));
    return view;
}

std::vector<std::uint8_t> Decoded(const osi3::CameraSensorView& camera) {
    const CameraView view = DecodeCameraView(camera);
    EXPECT_FALSE(view.problem.has_value()) << (view.problem ? view.problem->message : "");
    return view.image ? view.image->rgb : std::vector<std::uint8_t> {};
}

std::string ProblemOf(const osi3::CameraSensorView& camera) {
    const CameraView view = DecodeCameraView(camera);
    EXPECT_FALSE(view.image.has_value());
    return view.problem ? view.problem->message : "";
}

// Two rows of three pixels: A B C / D E F.
const std::string kRgb3x2 = Bytes({0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22, 0x30, 0x31, 0x32, 0x40, 0x41, 0x42, 0x50, 0x51, 0x52});

}  // namespace

TEST(CameraImageTest, CamerasOfDifferentStreamsAreDifferent) {
    EXPECT_LT((CameraId {"a", 9}), (CameraId {"b", 0}));
    EXPECT_NE((CameraId {"a", 1}), (CameraId {"b", 1}));
}

TEST(CameraImageTest, DecodesRgbU8) {
    EXPECT_EQ(Decoded(Camera(1, 3, 1, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22}))),
              Rgb({0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22}));
}

TEST(CameraImageTest, MirrorsRgbU8RightToLeftBackPerRow) {
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, kRgb3x2, Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM)),
              Rgb({0x20, 0x21, 0x22, 0x10, 0x11, 0x12, 0x01, 0x02, 0x03, 0x50, 0x51, 0x52, 0x40, 0x41, 0x42, 0x30, 0x31, 0x32}));
}

TEST(CameraImageTest, MirrorsRgbU8BottomToTopBack) {
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, kRgb3x2, Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP)),
              Rgb({0x30, 0x31, 0x32, 0x40, 0x41, 0x42, 0x50, 0x51, 0x52, 0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22}));
}

TEST(CameraImageTest, DecodesRgbU16ScaledToEightBits) {
    const auto rgb = Decoded(Camera(1, 2, 1, Configuration::CHANNEL_FORMAT_RGB_U16_LIN, Values16({0, 32768, 65535, 257, 1000, 65280})));
    EXPECT_EQ(rgb, (std::vector<std::uint8_t> {0, Scaled(32768), 255, 1, Scaled(1000), Scaled(65280)}));
}

TEST(CameraImageTest, MirrorsRgbU16) {
    const std::string data = Values16({100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100, 1200});
    EXPECT_EQ(Decoded(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_RGB_U16_LIN, data, Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM)),
              (std::vector<std::uint8_t> {Scaled(400), Scaled(500), Scaled(600), Scaled(100), Scaled(200), Scaled(300), Scaled(1000), Scaled(1100), Scaled(1200), Scaled(700),
                                          Scaled(800), Scaled(900)}));
    EXPECT_EQ(Decoded(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_RGB_U16_LIN, data, Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP)),
              (std::vector<std::uint8_t> {Scaled(700), Scaled(800), Scaled(900), Scaled(1000), Scaled(1100), Scaled(1200), Scaled(100), Scaled(200), Scaled(300), Scaled(400),
                                          Scaled(500), Scaled(600)}));
}

TEST(CameraImageTest, DecodesMonoU8AsGray) { EXPECT_EQ(Decoded(Camera(1, 3, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({0, 128, 255}))), Gray({0, 128, 255})); }

TEST(CameraImageTest, MirrorsMonoU8) {
    const std::string data = Bytes({1, 2, 3, 4, 5, 6});
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, data, Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM)), Gray({3, 2, 1, 6, 5, 4}));
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, data, Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP)), Gray({4, 5, 6, 1, 2, 3}));
}

TEST(CameraImageTest, DecodesMonoU16AsScaledGray) {
    EXPECT_EQ(Decoded(Camera(1, 3, 1, Configuration::CHANNEL_FORMAT_MONO_U16_LIN, Values16({0, 32768, 65535}))), Gray({0, Scaled(32768), 255}));
}

TEST(CameraImageTest, MirrorsMonoU16) {
    const std::string data = Values16({100, 200, 300, 400, 500, 600});
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_MONO_U16_LIN, data, Configuration::PIXEL_ORDER_RIGHT_LEFT_TOP_BOTTOM)),
              Gray({Scaled(300), Scaled(200), Scaled(100), Scaled(600), Scaled(500), Scaled(400)}));
    EXPECT_EQ(Decoded(Camera(1, 3, 2, Configuration::CHANNEL_FORMAT_MONO_U16_LIN, data, Configuration::PIXEL_ORDER_LEFT_RIGHT_BOTTOM_TOP)),
              Gray({Scaled(400), Scaled(500), Scaled(600), Scaled(100), Scaled(200), Scaled(300)}));
}

TEST(CameraImageTest, IgnoresBytesBeyondTheImage) {
    EXPECT_EQ(Decoded(Camera(1, 1, 1, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3, 0xAA, 0xBB}))), Rgb({1, 2, 3}));
    EXPECT_EQ(Decoded(Camera(1, 2, 1, Configuration::CHANNEL_FORMAT_MONO_U16_LIN, Values16({0, 65535, 1234}))), Gray({0, 255}));
}

TEST(CameraImageTest, KeepsTheMetadataOfTheCamera) {
    const CameraView view = DecodeCameraView(Camera(42, 2, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1, 2})));
    EXPECT_EQ(view.sensor_id, 42U);
    EXPECT_EQ(view.width, 2U);
    EXPECT_EQ(view.height, 1U);
    EXPECT_EQ(view.channel_format, "MONO_U8_LIN");
    ASSERT_TRUE(view.image.has_value());
    EXPECT_EQ(view.image->width, 2U);
    EXPECT_EQ(view.image->height, 1U);
}

TEST(CameraImageTest, UsesTheFirstSupportedChannelFormat) {
    osi3::CameraSensorView camera = Camera(1, 1, 1, Configuration::CHANNEL_FORMAT_BAYER_BGGR_U8_LIN, Bytes({7, 8, 9}));
    camera.mutable_view_configuration()->add_channel_format(Configuration::CHANNEL_FORMAT_RGB_U8_LIN);
    camera.mutable_view_configuration()->add_channel_format(Configuration::CHANNEL_FORMAT_MONO_U8_LIN);

    const CameraView view = DecodeCameraView(camera);

    EXPECT_EQ(view.channel_format, "RGB_U8_LIN");
    ASSERT_TRUE(view.image.has_value());
    EXPECT_EQ(view.image->rgb, Rgb({7, 8, 9}));
}

TEST(CameraImageTest, ReportsUnsupportedChannelFormats) {
    osi3::CameraSensorView camera = Camera(3, 1, 1, Configuration::CHANNEL_FORMAT_BAYER_BGGR_U16_LIN, Bytes({1, 2}));
    camera.mutable_view_configuration()->add_channel_format(Configuration::CHANNEL_FORMAT_RGB_F32_LIN);

    const CameraView view = DecodeCameraView(camera);

    EXPECT_FALSE(view.image.has_value());
    EXPECT_EQ(view.channel_format, "Unsupported Channel Format");
    ASSERT_TRUE(view.problem.has_value());
    EXPECT_EQ(view.problem->severity, report::Severity::kWarning);
    EXPECT_EQ(view.problem->source, "Camera 3");
    EXPECT_THAT(view.problem->message, HasSubstr("BAYER_BGGR_U16_LIN, RGB_F32_LIN"));
    EXPECT_THAT(view.problem->hint, HasSubstr("CHANNEL_FORMAT_RGB_U8_LIN"));
}

TEST(CameraImageTest, ReportsAMissingChannelFormat) {
    osi3::CameraSensorView camera = Camera(1, 1, 1, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3}));
    camera.mutable_view_configuration()->clear_channel_format();
    EXPECT_THAT(ProblemOf(camera), HasSubstr("no channel format"));
}

TEST(CameraImageTest, ReportsAMissingViewConfiguration) {
    osi3::CameraSensorView camera;
    camera.set_image_data(Bytes({1, 2, 3}));

    const CameraView view = DecodeCameraView(camera);

    EXPECT_FALSE(view.image.has_value());
    EXPECT_EQ(view.sensor_id, 0U);
    ASSERT_TRUE(view.problem.has_value());
    EXPECT_EQ(view.problem->source, "Camera 0");
    EXPECT_THAT(view.problem->message, HasSubstr("no view_configuration"));
}

TEST(CameraImageTest, ReportsAZeroImageSize) {
    EXPECT_THAT(ProblemOf(Camera(1, 0, 1, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3}))), HasSubstr("0 x 1 is invalid"));
    EXPECT_THAT(ProblemOf(Camera(1, 1, 0, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1}))), HasSubstr("1 x 0 is invalid"));
}

TEST(CameraImageTest, ReportsMissingImageData) { EXPECT_THAT(ProblemOf(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, "")), HasSubstr("no image_data")); }

TEST(CameraImageTest, ReportsTooLittleImageData) {
    EXPECT_EQ(ProblemOf(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3, 4, 5, 6, 7, 8, 9}))),
              "The image_data is too short for 2 x 2 pixels in RGB_U8_LIN (12 bytes).");
    EXPECT_THAT(ProblemOf(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_MONO_U16_LIN, Values16({1, 2, 3}))), HasSubstr("(8 bytes)"));
    EXPECT_THAT(ProblemOf(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_RGB_U16_LIN, Values16({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}))), HasSubstr("(24 bytes)"));
    EXPECT_THAT(ProblemOf(Camera(1, 2, 2, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1, 2, 3}))), HasSubstr("(4 bytes)"));
}

TEST(CameraImageTest, ReportsImagesTooLargeToShowWithoutOverflow) {
    const std::uint32_t huge = 0xFFFFFFFFU;
    osi3::CameraSensorView camera = Camera(1, 1, 1, Configuration::CHANNEL_FORMAT_RGB_U16_LIN, Values16({1, 2, 3}));
    camera.mutable_view_configuration()->set_number_of_pixels_horizontal(huge);
    camera.mutable_view_configuration()->set_number_of_pixels_vertical(huge);
    EXPECT_THAT(ProblemOf(camera), HasSubstr("4294967295 x 4294967295 is too large"));
    camera.mutable_view_configuration()->set_number_of_pixels_horizontal(10'001);
    camera.mutable_view_configuration()->set_number_of_pixels_vertical(10'000);
    EXPECT_THAT(ProblemOf(camera), HasSubstr("10001 x 10000 is too large"));
    camera.mutable_view_configuration()->set_number_of_pixels_horizontal(10'000);
    EXPECT_THAT(ProblemOf(camera), HasSubstr("too short"));
}

TEST(CameraImageTest, TheProblemDoesNotDependOnTheFrame) {
    // Identical problems in every frame, so that the Reporter counts their repeats.
    const auto first = DecodeCameraView(Camera(1, 4, 4, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3})));
    const auto second = DecodeCameraView(Camera(1, 4, 4, Configuration::CHANNEL_FORMAT_RGB_U8_LIN, Bytes({1, 2, 3, 4, 5, 6})));
    ASSERT_TRUE(first.problem && second.problem);
    EXPECT_EQ(first.problem->message, second.problem->message);
    EXPECT_EQ(first.problem->source, second.problem->source);
}

TEST(CameraImageTest, ReportsUnsupportedPixelOrders) {
    // Values OSI does not define end up in the unknown fields when parsed (proto2), so only PIXEL_ORDER_OTHER can arrive.
    EXPECT_THAT(ProblemOf(Camera(1, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1}), Configuration::PIXEL_ORDER_OTHER)), HasSubstr("PIXEL_ORDER_OTHER"));
}

TEST(CameraImageTest, NamesAllChannelFormats) {
    const std::vector<std::pair<int, std::string>> expected {{Configuration::CHANNEL_FORMAT_UNKNOWN, "CHANNEL_FORMAT_UNKNOWN"},
                                                             {Configuration::CHANNEL_FORMAT_OTHER, "CHANNEL_FORMAT_OTHER"},
                                                             {Configuration::CHANNEL_FORMAT_MONO_U8_LIN, "MONO_U8_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_MONO_U16_LIN, "MONO_U16_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_MONO_U32_LIN, "MONO_U32_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_MONO_F32_LIN, "MONO_F32_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_RGB_U8_LIN, "RGB_U8_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_RGB_U16_LIN, "RGB_U16_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_RGB_U32_LIN, "RGB_U32_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_RGB_F32_LIN, "RGB_F32_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_BAYER_BGGR_U8_LIN, "BAYER_BGGR_U8_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_BAYER_RGGB_F32_LIN, "BAYER_RGGB_F32_LIN"},
                                                             {Configuration::CHANNEL_FORMAT_RCCB_F32_LIN, "RCCB_F32_LIN"},
                                                             {9999, "CHANNEL_FORMAT_OTHER"},
                                                             {-1, "CHANNEL_FORMAT_OTHER"}};
    for (const auto& [format, name] : expected) {
        EXPECT_EQ(ChannelFormatName(format), name) << format;
    }
}

TEST(CameraImageTest, SupportsMonoAndRgbWithEightAndSixteenBits) {
    for (int format = Configuration::ChannelFormat_MIN; format <= Configuration::ChannelFormat_MAX; ++format) {
        const bool supported = format == Configuration::CHANNEL_FORMAT_MONO_U8_LIN || format == Configuration::CHANNEL_FORMAT_MONO_U16_LIN ||
                               format == Configuration::CHANNEL_FORMAT_RGB_U8_LIN || format == Configuration::CHANNEL_FORMAT_RGB_U16_LIN;
        EXPECT_EQ(IsSupportedChannelFormat(format), supported) << format;
    }
}

TEST(CameraImageTest, ListsTheCamerasOfTheFirstSensorView) {
    osi3::SensorData sensor_data;
    EXPECT_TRUE(CameraSensorIds(sensor_data).empty());
    auto* sensor_view = sensor_data.add_sensor_view();
    *sensor_view->add_camera_sensor_view() = Camera(5, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1}));
    *sensor_view->add_camera_sensor_view() = Camera(2, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1}));
    *sensor_data.add_sensor_view()->add_camera_sensor_view() = Camera(9, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({1}));

    EXPECT_EQ(CameraSensorIds(sensor_data), (std::vector<std::uint64_t> {5, 2}));
}

TEST(CameraImageTest, DecodesOnlyTheRequestedCamerasOnce) {
    osi3::SensorData sensor_data;
    EXPECT_TRUE(DecodeCameraViews(sensor_data, {1}).empty());
    auto* sensor_view = sensor_data.add_sensor_view();
    *sensor_view->add_camera_sensor_view() = Camera(5, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({50}));
    *sensor_view->add_camera_sensor_view() = Camera(2, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({20}));
    *sensor_view->add_camera_sensor_view() = Camera(5, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({51}));
    *sensor_view->add_camera_sensor_view() = Camera(7, 1, 1, Configuration::CHANNEL_FORMAT_MONO_U8_LIN, Bytes({70}));

    const std::vector<CameraView> views = DecodeCameraViews(sensor_data, {7, 5});

    ASSERT_EQ(views.size(), 2U);
    EXPECT_EQ(views[0].sensor_id, 5U);
    ASSERT_TRUE(views[0].image.has_value());
    EXPECT_EQ(views[0].image->rgb, Gray({50}));
    EXPECT_EQ(views[1].sensor_id, 7U);
}

TEST(CameraImageTest, NamesTheReportSourceAfterTheCamera) { EXPECT_EQ(CameraReportSource(12), "Camera 12"); }

}  // namespace vecosim::visualization
