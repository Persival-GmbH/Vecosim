// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Two-stream render smoke test: draws a frame set of two synthetic streams in the 3D view under
// Xvfb with Mesa llvmpipe. The ground-truth stream has a host vehicle far from the origin and no sensors; the second
// stream is a lidar's SensorData without a ground truth. Its detections must be drawn (in red) on the ground-truth
// stream's host vehicle, which the camera follows: placed anywhere else, they would be out of view.

#include <cstdlib>
#include <iostream>
#include <memory>

#include <QApplication>
#include <QImage>
#include <QSignalSpy>
#include <QTest>

#include "data/data_model.h"
#include "gui/scene_view.h"
#include "report/reporter.h"
#include "visualization/point_cloud_style.h"

namespace {

using vecosim::visualization::PointCloudId;
using vecosim::visualization::PointCloudKind;

constexpr double kHostX = 1000.0;
constexpr double kHostY = -500.0;
constexpr int kWaitMilliseconds = 60000;
constexpr int kMinimumRedPixels = 500;
constexpr int kDetectionsPerRow = 30;
constexpr const char* kLidarStream = "lidar.OSMPSensorDataOut";

// A SensorView (normalized into a SensorData) with a host vehicle far from the origin.
std::shared_ptr<const osi3::SensorData> GroundTruthMessage() {
    auto message = std::make_shared<osi3::SensorData>();
    osi3::SensorView& view = *message->add_sensor_view();
    view.mutable_host_vehicle_id()->set_value(7);
    osi3::GroundTruth& ground_truth = *view.mutable_global_ground_truth();
    ground_truth.mutable_host_vehicle_id()->set_value(7);
    osi3::MovingObject& host = *ground_truth.add_moving_object();
    host.mutable_id()->set_value(7);
    host.set_type(osi3::MovingObject::TYPE_VEHICLE);
    host.mutable_base()->mutable_position()->set_x(kHostX);
    host.mutable_base()->mutable_position()->set_y(kHostY);
    host.mutable_base()->mutable_position()->set_z(0.75);
    host.mutable_base()->mutable_dimension()->set_length(4.5);
    host.mutable_base()->mutable_dimension()->set_width(1.8);
    host.mutable_base()->mutable_dimension()->set_height(1.5);
    host.mutable_vehicle_attributes()->mutable_bbcenter_to_rear()->set_x(-1.4);
    return message;
}

// A lidar's SensorData without ground truth: a wall of detections 8 to 12 m ahead of the sensor.
std::shared_ptr<const osi3::SensorData> LidarMessage() {
    auto message = std::make_shared<osi3::SensorData>();
    osi3::LidarDetectionData& lidar = *message->mutable_feature_data()->add_lidar_sensor();
    lidar.mutable_header()->mutable_sensor_id()->set_value(0);
    lidar.mutable_header()->mutable_mounting_position()->mutable_position()->set_x(1.5);
    lidar.mutable_header()->mutable_mounting_position()->mutable_position()->set_z(1.5);
    for (int row = 0; row < kDetectionsPerRow; ++row) {
        for (int column = 0; column < kDetectionsPerRow; ++column) {
            osi3::LidarDetection& detection = *lidar.add_detection();
            detection.mutable_position()->set_distance(10.0);
            detection.mutable_position()->set_azimuth(-0.6 + 1.2 * column / kDetectionsPerRow);
            detection.mutable_position()->set_elevation(-0.15 + 0.3 * row / kDetectionsPerRow);
            detection.set_intensity(50.0);
        }
    }
    return message;
}

vecosim::data::FrameSet TwoStreamFrameSet() {
    vecosim::data::DataModel model;
    const auto ground_truth = model.AddStream("source.OSMPSensorViewOut", vecosim::osi::OsiMessageType::kSensorView, "source.OSMPSensorViewOut");
    const auto lidar = model.AddStream(kLidarStream, vecosim::osi::OsiMessageType::kSensorData, kLidarStream);
    model.AddFrame(lidar, vecosim::data::Frame {0, 0, LidarMessage()});
    model.AddFrame(ground_truth, vecosim::data::Frame {0, 0, GroundTruthMessage()});
    return model.Snapshot();
}

bool IsRed(const QRgb pixel) { return qRed(pixel) > 200 && qGreen(pixel) < 60 && qBlue(pixel) < 60; }

int CountRedPixels(const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            count += IsRed(image.pixel(x, y)) ? 1 : 0;
        }
    }
    return count;
}

}  // namespace

int main(int argc, char* argv[]) {
    const QApplication application(argc, argv);
    auto reporter = std::make_shared<vecosim::report::Reporter>();
    vecosim::gui::SceneView view(reporter);
    view.resize(800, 600);
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) {
        std::cerr << "The 3D view was not shown.\n";
        return EXIT_FAILURE;
    }
    vecosim::visualization::PointCloudStyle style = vecosim::visualization::DefaultStyle(PointCloudKind::kLidarDetection);
    style.channel = vecosim::visualization::PointChannel::kSensorId;
    style.color = glm::vec3(1.0F, 0.0F, 0.0F);
    style.size_pixels = 8.0F;
    view.SetPointCloudStyles({{PointCloudId {PointCloudKind::kLidarDetection, 0, kLidarStream}, style}});
    view.SetShowOccludedDetections(true);

    QSignalSpy completed(&view, &vecosim::gui::SceneView::FrameCompleted);
    view.ShowFrameSet(TwoStreamFrameSet(), {}, true);
    const quint64 serial = view.ContentSerial();
    if (!QTest::qWaitFor([&] { return !completed.isEmpty() && completed.last().at(0).toULongLong() == serial; }, kWaitMilliseconds)) {
        std::cerr << "The frame set was not drawn completely.\n";
        return EXIT_FAILURE;
    }
    const QImage image = view.grabFramebuffer();
    if (argc > 1) {
        image.save(QString::fromLocal8Bit(argv[1]));
    }
    const int red = CountRedPixels(image);
    std::cout << "Red lidar pixels: " << red << '\n';
    if (red < kMinimumRedPixels) {
        std::cerr << "The second stream's lidar detections are not drawn on the ground-truth stream's host vehicle.\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
