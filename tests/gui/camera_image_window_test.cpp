// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/camera_image_window.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QListWidget>
#include <QSignalSpy>
#include <QTest>

#include "gui/camera_image_view.h"

namespace vecosim::gui {

namespace {

using Configuration = osi3::CameraSensorViewConfiguration;

class RecordingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, const std::size_t occurrences) override { reports_.emplace_back(report, occurrences); }

    [[nodiscard]] const std::vector<std::pair<report::Report, std::size_t>>& Reports() const { return reports_; }

   private:
    std::vector<std::pair<report::Report, std::size_t>> reports_;
};

// A camera with a solid RGB_U8 image, or with too little image data if broken.
void AddCamera(osi3::SensorData& frame, const std::uint64_t id, const int width, const int height, const unsigned char red, const bool broken = false) {
    if (frame.sensor_view_size() == 0) {
        frame.add_sensor_view();
    }
    auto* camera = frame.mutable_sensor_view(0)->add_camera_sensor_view();
    auto* configuration = camera->mutable_view_configuration();
    configuration->mutable_sensor_id()->set_value(id);
    configuration->set_number_of_pixels_horizontal(static_cast<std::uint32_t>(width));
    configuration->set_number_of_pixels_vertical(static_cast<std::uint32_t>(height));
    configuration->add_channel_format(Configuration::CHANNEL_FORMAT_RGB_U8_LIN);
    std::string data;
    for (int pixel = 0; pixel < width * height; ++pixel) {
        data += {static_cast<char>(red), 0, 0};
    }
    camera->set_image_data(broken ? data.substr(0, 1) : data);
}

QListWidget* List(const CameraImageWindow& window) { return window.findChild<QListWidget*>(); }

}  // namespace

class CameraImageWindowTest : public QObject {
    Q_OBJECT

   private slots:

    static void IsASeparateWindow() {
        QWidget parent;
        const CameraImageWindow window(nullptr, &parent);

        QVERIFY(window.isWindow());
        QCOMPARE(window.windowTitle(), QStringLiteral("Camera Sensor View"));
        QVERIFY(window.isHidden());
    }

    static void ListsTheShownCamerasWithThumbnailsAndSelectsTheFirst() {
        CameraImageWindow window(nullptr);
        osi3::SensorData frame;
        AddCamera(frame, 4, 32, 16, 200);
        AddCamera(frame, 1, 8, 8, 100);
        AddCamera(frame, 9, 8, 8, 50);

        window.ShowFrame(frame, {1, 4});

        QCOMPARE(window.ListedCameras(), (std::vector<std::uint64_t> {4, 1}));
        QCOMPARE(List(window)->count(), 2);
        QCOMPARE(List(window)->item(0)->text(), QStringLiteral("Camera: 4\n32x16\nRGB_U8_LIN"));
        QCOMPARE(List(window)->iconSize(), QSize(160, 90));
        QVERIFY(!List(window)->item(0)->icon().isNull());
        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(4));
        QCOMPARE(List(window)->currentRow(), 0);
        QCOMPARE(window.ShownImage().size(), QSize(32, 16));
        QCOMPARE(window.ShownImage().pixelColor(0, 0), QColor(200, 0, 0));
    }

    static void SelectingAThumbnailShowsItsImage() {
        CameraImageWindow window(nullptr);
        osi3::SensorData frame;
        AddCamera(frame, 4, 32, 16, 200);
        AddCamera(frame, 1, 8, 8, 100);
        window.ShowFrame(frame, {1, 4});

        List(window)->setCurrentRow(1);

        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(1));
        QCOMPARE(window.ShownImage().pixelColor(0, 0), QColor(100, 0, 0));
    }

    static void KeepsTheSelectionAndUpdatesTheImageWithEveryFrame() {
        CameraImageWindow window(nullptr);
        osi3::SensorData first;
        AddCamera(first, 4, 8, 8, 200);
        AddCamera(first, 1, 8, 8, 100);
        window.ShowFrame(first, {1, 4});
        window.SelectCamera(1);
        QListWidgetItem* item = List(window)->item(1);

        osi3::SensorData second;
        AddCamera(second, 4, 8, 8, 210);
        AddCamera(second, 1, 8, 8, 110);
        window.ShowFrame(second, {1, 4});

        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(1));
        QCOMPARE(List(window)->item(1), item);
        QCOMPARE(window.ShownImage().pixelColor(0, 0), QColor(110, 0, 0));
    }

    static void SelectsTheFirstCameraWhenTheSelectedOneIsNoLongerShown() {
        CameraImageWindow window(nullptr);
        osi3::SensorData frame;
        AddCamera(frame, 4, 8, 8, 200);
        AddCamera(frame, 1, 8, 8, 100);
        window.ShowFrame(frame, {1, 4});
        window.SelectCamera(1);

        window.ShowFrame(frame, {4});

        QCOMPARE(window.ListedCameras(), (std::vector<std::uint64_t> {4}));
        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(4));
    }

    static void ShowsAndReportsTheProblemOfABrokenImageOncePerCamera() {
        auto reporter = std::make_shared<report::Reporter>();
        auto sink = std::make_shared<RecordingSink>();
        reporter->AddSink(sink);
        CameraImageWindow window(reporter);
        osi3::SensorData frame;
        AddCamera(frame, 3, 4, 4, 100, true);
        AddCamera(frame, 5, 4, 4, 100);

        window.ShowFrame(frame, {3, 5});
        window.ShowFrame(frame, {3, 5});

        QVERIFY(window.ShownImage().isNull());
        QVERIFY(window.ShownProblem().contains(QStringLiteral("too short")));
        QCOMPARE(List(window)->item(0)->text(), QStringLiteral("Camera: 3\n4x4\nRGB_U8_LIN"));
        QVERIFY(!List(window)->item(0)->icon().isNull());
        // Reported once; the repeat is only counted.
        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QCOMPARE(sink->Reports().front().first.source, std::string("Camera 3"));
        QCOMPARE(sink->Reports().front().first.severity, report::Severity::kWarning);

        window.SelectCamera(5);
        QVERIFY(window.ShownProblem().isEmpty());
        QVERIFY(!window.ShownImage().isNull());
    }

    static void AFrameWithoutCamerasKeepsTheSelection() {
        CameraImageWindow window(nullptr);
        osi3::SensorData frame;
        AddCamera(frame, 4, 8, 8, 200);
        AddCamera(frame, 1, 8, 8, 100);
        window.ShowFrame(frame, {1, 4});
        window.SelectCamera(1);

        window.ShowFrame(osi3::SensorData(), {1, 4});
        QVERIFY(!window.SelectedCamera().has_value());
        window.ShowFrame(frame, {1, 4});

        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(1));
    }

    static void ClearEmptiesTheList() {
        CameraImageWindow window(nullptr);
        osi3::SensorData frame;
        AddCamera(frame, 4, 8, 8, 200);
        window.ShowFrame(frame, {4});

        window.Clear();

        QVERIFY(window.ListedCameras().empty());
        window.ShowFrame(frame, {4});
        QCOMPARE(window.SelectedCamera(), std::optional<std::uint64_t>(4));
        window.Clear();
        QCOMPARE(List(window)->count(), 0);
        QVERIFY(!window.SelectedCamera().has_value());
        QVERIFY(window.ShownImage().isNull());
    }

    static void ClosingEmitsClosed() {
        CameraImageWindow window(nullptr);
        window.show();
        const QSignalSpy closed(&window, &CameraImageWindow::Closed);

        window.close();

        QCOMPARE(closed.count(), 1);
        QVERIFY(window.isHidden());
    }

    static void ConvertsDecodedImagesWithOddRowLengths() {
        visualization::CameraImage image;
        image.width = 3;
        image.height = 2;
        image.rgb = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};

        const QImage converted = ToQImage(image);

        QCOMPARE(converted.size(), QSize(3, 2));
        QCOMPARE(converted.pixelColor(0, 0), QColor(1, 2, 3));
        QCOMPARE(converted.pixelColor(2, 0), QColor(7, 8, 9));
        QCOMPARE(converted.pixelColor(0, 1), QColor(10, 11, 12));
        QCOMPARE(converted.pixelColor(2, 1), QColor(16, 17, 18));
    }

    static void ConvertsNoImageForInconsistentData() {
        visualization::CameraImage image;
        QVERIFY(ToQImage(image).isNull());
        image.width = 2;
        image.height = 2;
        image.rgb = {1, 2, 3};
        QVERIFY(ToQImage(image).isNull());
    }

    static void FitsTheImageCenteredWithItsAspectRatio() {
        QCOMPARE(FitImage(QSize(200, 100), QRect(0, 0, 400, 400)), QRect(0, 100, 400, 200));
        QCOMPARE(FitImage(QSize(16, 128), QRect(10, 0, 400, 256)), QRect(194, 0, 32, 256));
        QVERIFY(FitImage(QSize(), QRect(0, 0, 10, 10)).isEmpty());
        QVERIFY(FitImage(QSize(10, 10), QRect()).isEmpty());
    }

    static void ThumbnailsFitTheThumbnailSizeCentered() {
        QImage large(1920, 1080, QImage::Format_RGB32);
        large.fill(Qt::red);
        const QImage reduced = Thumbnail(large, QSize(160, 90));
        QCOMPARE(reduced.size(), QSize(160, 90));
        QCOMPARE(reduced.pixelColor(80, 45), QColor(Qt::red));

        QImage narrow(16, 128, QImage::Format_RGB32);
        narrow.fill(Qt::blue);
        const QImage centered = Thumbnail(narrow, QSize(160, 90));
        QCOMPARE(centered.size(), QSize(160, 90));
        QCOMPARE(centered.pixelColor(80, 45), QColor(Qt::blue));
        QCOMPARE(centered.pixelColor(10, 45).alpha(), 0);

        // Enlarged without filtering, so the pixels stay sharp.
        QImage small(2, 1, QImage::Format_RGB32);
        small.setPixelColor(0, 0, Qt::green);
        small.setPixelColor(1, 0, Qt::black);
        const QImage enlarged = Thumbnail(small, QSize(160, 90));
        QCOMPARE(enlarged.pixelColor(79, 45), QColor(Qt::green));
        QCOMPARE(enlarged.pixelColor(80, 45), QColor(Qt::black));
        QVERIFY(Thumbnail(QImage(), QSize(160, 90)).isNull());
    }

    static void TheViewDrawsTheImageInTheFittedRectangle() {
        CameraImageView view;
        view.resize(400, 400);
        QImage image(200, 100, QImage::Format_RGB32);
        image.fill(Qt::red);
        view.SetImage(image);

        QCOMPARE(view.ImageRect(), QRect(0, 100, 400, 200));
        const QImage grabbed = view.grab().toImage();
        QCOMPARE(grabbed.pixelColor(200, 200), QColor(Qt::red));
        QCOMPARE(grabbed.pixelColor(200, 10), view.palette().color(QPalette::Window));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::CameraImageWindowTest)
#include "camera_image_window_test.moc"
