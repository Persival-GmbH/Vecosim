// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Road effects smoke test: draws a frame of the example trace under Xvfb with Mesa llvmpipe, with the water film of its
// lanes and the speed of its vehicles changed, and checks that a wet road and the road spray change the image: a wet
// road looks different from a dry one, one wet lane differs from all lanes wet, and the spray grows with the speed.
// With an output folder, every variant is saved as a PNG for a visual check.
//
// Usage: road_effects_smoke_test <example trace> <asset folder> [output folder]

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTest>

#include "data/data_model.h"
#include "gui/scene_view.h"
#include "osi/trace_file_name.h"
#include "osi/trace_reader.h"
#include "report/reporter.h"

namespace {

constexpr int kWaitMilliseconds = 180000;
constexpr double kKmPerHourToMetersPerSecond = 1.0 / 3.6;
/// Each variant is shown at a time far from the previous one, so that the spray starts anew for its vehicles.
constexpr std::int64_t kVariantTimeStepNanoseconds = 100'000'000'000;

/// Time for the events of a camera drag to be handled.
constexpr int kSettleMilliseconds = 200;
/// The drag in pixels that turns the camera to look at the host vehicle from low behind its side.
const QPoint kLowSideDrag(130, -15);

/// Least mean color difference per channel (0 to 255) that counts as a visible change of the image.
constexpr double kVisibleDifference = 0.5;

struct Variant {
    std::string name;
    double water_film_mm = 0.0;            ///< Water film of every lane.
    bool host_lane_only = false;           ///< Only the host vehicle's lane gets the water film; the others stay dry.
    std::optional<double> speed_km_per_h;  ///< Speed of every vehicle along its heading; the trace's own without a value.
};

osi3::GroundTruth* GroundTruthOf(osi3::SensorData& message) {
    if (message.sensor_view_size() == 0 || !message.sensor_view(0).has_global_ground_truth()) {
        return nullptr;
    }
    return message.mutable_sensor_view(0)->mutable_global_ground_truth();
}

/// The lane whose centerline passes nearest to the host vehicle (traces need not assign lanes to vehicles).
std::optional<std::uint64_t> HostLane(const osi3::GroundTruth& ground_truth) {
    const osi3::MovingObject* host = nullptr;
    for (const auto& object : ground_truth.moving_object()) {
        if (object.id().value() == ground_truth.host_vehicle_id().value()) {
            host = &object;
        }
    }
    if (host == nullptr) {
        return std::nullopt;
    }
    std::optional<std::uint64_t> nearest;
    double nearest_distance = 0.0;
    for (const auto& lane : ground_truth.lane()) {
        for (const auto& point : lane.classification().centerline()) {
            const double distance = std::hypot(point.x() - host->base().position().x(), point.y() - host->base().position().y());
            if (!nearest || distance < nearest_distance) {
                nearest = lane.id().value();
                nearest_distance = distance;
            }
        }
    }
    return nearest;
}

/// The host's lane with the lanes before and after it (`lane_pairing`), so the whole driving lane along the road.
std::set<std::uint64_t> HostDrivingLane(const osi3::GroundTruth& ground_truth) {
    std::set<std::uint64_t> lanes;
    const std::optional<std::uint64_t> host_lane = HostLane(ground_truth);
    if (!host_lane) {
        return lanes;
    }
    std::vector<std::uint64_t> open {*host_lane};
    while (!open.empty()) {
        const std::uint64_t id = open.back();
        open.pop_back();
        if (!lanes.insert(id).second) {
            continue;
        }
        for (const auto& lane : ground_truth.lane()) {
            if (lane.id().value() != id) {
                continue;
            }
            for (const auto& pairing : lane.classification().lane_pairing()) {
                for (const auto* neighbor : {&pairing.antecessor_lane_id(), &pairing.successor_lane_id()}) {
                    if (neighbor->has_value()) {
                        open.push_back(neighbor->value());
                    }
                }
            }
        }
    }
    return lanes;
}

std::shared_ptr<const osi3::SensorData> Apply(const osi3::SensorData& frame, const Variant& variant) {
    auto message = std::make_shared<osi3::SensorData>(frame);
    message->clear_feature_data();  // the trace's lidar points would hide the road
    osi3::GroundTruth* ground_truth = GroundTruthOf(*message);
    const std::set<std::uint64_t> host_lanes = HostDrivingLane(*ground_truth);
    for (auto& lane : *ground_truth->mutable_lane()) {
        const bool wet = !variant.host_lane_only || host_lanes.count(lane.id().value()) > 0;
        lane.mutable_classification()->mutable_road_condition()->set_surface_water_film(wet ? variant.water_film_mm : 0.0);
    }
    if (variant.speed_km_per_h) {
        const double speed = *variant.speed_km_per_h * kKmPerHourToMetersPerSecond;
        for (auto& object : *ground_truth->mutable_moving_object()) {
            const double yaw = object.base().orientation().yaw();
            object.mutable_base()->mutable_velocity()->set_x(speed * std::cos(yaw));
            object.mutable_base()->mutable_velocity()->set_y(speed * std::sin(yaw));
            object.mutable_base()->mutable_velocity()->set_z(0.0);
        }
    }
    return message;
}

/// Turns the camera around the tracked host vehicle with a drag of the left mouse button, as a user would.
void DragCamera(QWidget& view, const QPoint& delta) {
    const QPoint start(view.width() / 2, view.height() / 2);
    QMouseEvent press(QEvent::MouseButtonPress, start, view.mapToGlobal(start), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&view, &press);
    constexpr int kSteps = 10;
    for (int step = 1; step <= kSteps; ++step) {
        const QPoint position = start + (delta * step / kSteps);
        QMouseEvent move(QEvent::MouseMove, position, view.mapToGlobal(position), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &move);
    }
    const QPoint end = start + delta;
    QMouseEvent release(QEvent::MouseButtonRelease, end, view.mapToGlobal(end), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&view, &release);
}

/// Mean absolute difference per color channel of two images of the same size.
double MeanDifference(const QImage& a, const QImage& b) {
    double sum = 0.0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    }
    return sum / (3.0 * a.width() * a.height());
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: road_effects_smoke_test <example trace> <asset folder> [output folder]\n";
        return EXIT_FAILURE;
    }
    const QApplication application(argc, argv);
    const std::filesystem::path trace = argv[1];
    const std::filesystem::path assets = argv[2];
    const std::filesystem::path output = argc > 3 ? std::filesystem::path(argv[3]) : std::filesystem::path();

    vecosim::osi::TraceReader reader(trace, vecosim::osi::MessageTypeFromTraceFileName(trace.filename().string()).value_or(vecosim::osi::OsiMessageType::kSensorData));
    // A frame in the middle of the trace, where the vehicles are on the road.
    const osi3::SensorData frame = reader.ReadFrame(reader.FrameCount() / 2);
    osi3::SensorData copy = frame;
    const osi3::GroundTruth* ground_truth = GroundTruthOf(copy);
    if (ground_truth == nullptr || ground_truth->lane_size() == 0) {
        std::cerr << "The trace has no lanes to make wet.\n";
        return EXIT_FAILURE;
    }
    const std::optional<std::uint64_t> host_lane = HostLane(*ground_truth);
    std::cout << "Lanes: " << ground_truth->lane_size() << ", lane boundaries: " << ground_truth->lane_boundary_size()
              << ", host lane: " << (host_lane ? std::to_string(*host_lane) : std::string("none")) << " with " << HostDrivingLane(*ground_truth).size() << " sections\n";

    auto reporter = std::make_shared<vecosim::report::Reporter>();
    vecosim::gui::SceneView view(reporter);
    view.SetAssetDirectory(assets);
    view.resize(1280, 720);
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) {
        std::cerr << "The 3D view was not shown.\n";
        return EXIT_FAILURE;
    }

    const std::vector<Variant> variants {
        {"wetness_0_dry", 0.0, false, 0.0},
        {"wetness_1_moist_0.1mm", 0.1, false, 0.0},
        {"wetness_2_wet_with_puddles_1mm", 1.0, false, 0.0},
        {"wetness_3_partly_flooded_3mm", 3.0, false, 0.0},
        {"wetness_4_flooded_10mm", 10.0, false, 0.0},
        {"wetness_5_host_lane_wet_others_dry_1mm", 1.0, true, 0.0},
        {"spray_0_30kmh_1mm", 1.0, false, 30.0},
        {"spray_1_60kmh_1mm", 1.0, false, 60.0},
        {"spray_2_90kmh_1mm", 1.0, false, 90.0},
        {"spray_3_130kmh_1mm", 1.0, false, 130.0},
        {"spray_4_90kmh_moist_0.1mm", 0.1, false, 90.0},
        {"spray_5_90kmh_flooded_10mm", 10.0, false, 90.0},
    };
    std::vector<QImage> images;
    for (std::size_t i = 0; i < variants.size(); ++i) {
        vecosim::data::DataModel model;
        const auto stream = model.AddStream("trace", vecosim::osi::OsiMessageType::kSensorData, "trace");
        model.AddFrame(stream, vecosim::data::Frame {0, static_cast<std::int64_t>(i) * kVariantTimeStepNanoseconds, Apply(frame, variants[i])});
        QSignalSpy completed(&view, &vecosim::gui::SceneView::FrameCompleted);
        view.ShowFrameSet(model.Snapshot(), trace.parent_path(), true);  // each variant from the default view
        const quint64 serial = view.ContentSerial();
        if (!QTest::qWaitFor([&] { return !completed.isEmpty() && completed.last().at(0).toULongLong() == serial; }, kWaitMilliseconds)) {
            std::cerr << "The variant " << variants[i].name << " was not drawn completely.\n";
            return EXIT_FAILURE;
        }
        images.push_back(view.grabFramebuffer());
        if (!output.empty()) {
            images.back().save(QString::fromStdString((output / (variants[i].name + ".png")).string()));
            // The spray also from low behind the side of the host vehicle, where its height shows.
            if (variants[i].speed_km_per_h && *variants[i].speed_km_per_h > 0.0) {
                DragCamera(view, kLowSideDrag);
                QTest::qWait(kSettleMilliseconds);  // grabFramebuffer() draws the turned view itself
                view.grabFramebuffer().save(QString::fromStdString((output / (variants[i].name + "_low_side.png")).string()));
            }
        }
    }

    const double wet = MeanDifference(images[0], images[2]);
    const double one_lane = MeanDifference(images[2], images[5]);
    const double spray_slow = MeanDifference(images[2], images[6]);
    const double spray_fast = MeanDifference(images[2], images[9]);
    std::cout << "Mean difference to the dry road: " << wet << "; one wet lane to all wet: " << one_lane << "; spray at 30 km/h: " << spray_slow << ", at 130 km/h: " << spray_fast
              << '\n';
    bool ok = true;
    if (wet < kVisibleDifference) {
        std::cerr << "A wet road looks like a dry one.\n";
        ok = false;
    }
    if (one_lane < kVisibleDifference / 4.0) {
        std::cerr << "One wet lane looks like all lanes wet.\n";
        ok = false;
    }
    if (spray_fast < kVisibleDifference || spray_fast <= spray_slow) {
        std::cerr << "The road spray does not grow with the speed.\n";
        ok = false;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
