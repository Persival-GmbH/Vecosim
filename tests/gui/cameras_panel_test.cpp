// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/cameras_panel.h"

#include <QCheckBox>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>

#include "gui/camera_section.h"

namespace vecosim::gui {

namespace {

QStringList Titles(const CamerasPanel& panel) {
    QStringList titles;
    for (const CameraSection* section : panel.Sections()) {
        titles << section->Title();
    }
    return titles;
}

QCheckBox* ShowImage(const CameraSection& section) { return section.findChild<QCheckBox*>(); }

}  // namespace

class CamerasPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void ListsTheCamerasBySensorId() {
        CamerasPanel panel;

        panel.ShowCameras({5, 0, 2});

        QCOMPARE(Titles(panel), (QStringList {QStringLiteral("Camera 0"), QStringLiteral("Camera 2"), QStringLiteral("Camera 5")}));
    }

    static void LabelsTheCamerasOfLiveStreamsWithTheirStream() {
        CamerasPanel panel;

        panel.ShowCameras("front.OSMPSensorDataOut", {1});
        panel.ShowCameras("back.OSMPSensorDataOut", {1});
        panel.ShowCameras({4});

        QCOMPARE(Titles(panel),
                 (QStringList {QStringLiteral("Camera 4"), QStringLiteral("back.OSMPSensorDataOut: Camera 1"), QStringLiteral("front.OSMPSensorDataOut: Camera 1")}));
        panel.Sections()[1]->SetImageShown(true);
        QVERIFY(panel.ShownCameraIds() == (std::vector<visualization::CameraId> {{"back.OSMPSensorDataOut", 1}}));
        QCOMPARE(panel.ShownCameras(), (std::vector<std::uint64_t> {1}));
    }

    static void AddsCamerasThatAppearLaterAndKeepsThoseThatDisappear() {
        CamerasPanel panel;

        panel.ShowCameras({2});
        panel.ShowCameras({2});
        panel.ShowCameras({1});

        QCOMPARE(Titles(panel), (QStringList {QStringLiteral("Camera 1"), QStringLiteral("Camera 2")}));
    }

    static void SectionHasTheEnableRowUnchecked() {
        const CameraSection section(3);

        QCOMPARE(section.SensorId(), std::uint64_t {3});
        QVERIFY(!section.IsExpanded());
        QVERIFY(!section.IsImageShown());
        QCOMPARE(ShowImage(section)->text(), QStringLiteral("Show image"));
        QCOMPARE(ShowImage(section)->toolTip(), QStringLiteral("Show/hide the camera image"));
        QCOMPARE(ShowImage(section)->focusPolicy(), Qt::NoFocus);
        QVERIFY(section.findChild<QLabel*>()->text() == QStringLiteral("Enable:"));
    }

    static void CheckingShowImageListsTheCameraAsShown() {
        CamerasPanel panel;
        panel.ShowCameras({4, 1});
        const QSignalSpy changed(&panel, &CamerasPanel::ShownCamerasChanged);

        ShowImage(*panel.Sections().at(1))->setChecked(true);
        ShowImage(*panel.Sections().at(0))->setChecked(true);

        QCOMPARE(changed.count(), 2);
        QCOMPARE(panel.ShownCameras(), (std::vector<std::uint64_t> {1, 4}));

        ShowImage(*panel.Sections().at(0))->setChecked(false);
        QCOMPARE(changed.count(), 3);
        QCOMPARE(panel.ShownCameras(), (std::vector<std::uint64_t> {4}));
    }

    static void HideAllImagesUnchecksEverySectionSilently() {
        CamerasPanel panel;
        panel.ShowCameras({1, 2});
        ShowImage(*panel.Sections().at(0))->setChecked(true);
        ShowImage(*panel.Sections().at(1))->setChecked(true);
        const QSignalSpy changed(&panel, &CamerasPanel::ShownCamerasChanged);

        panel.HideAllImages();

        QVERIFY(panel.ShownCameras().empty());
        QVERIFY(!panel.Sections().at(0)->IsImageShown());
        QCOMPARE(changed.count(), 0);
    }

    static void ResetRemovesTheSectionsAndAnnouncesHiddenImages() {
        CamerasPanel panel;
        panel.ShowCameras({1});
        const QSignalSpy changed(&panel, &CamerasPanel::ShownCamerasChanged);

        panel.Reset();
        QVERIFY(panel.Sections().empty());
        QCOMPARE(changed.count(), 0);

        panel.ShowCameras({1});
        ShowImage(*panel.Sections().at(0))->setChecked(true);
        panel.Reset();
        QCOMPARE(changed.count(), 2);
        QVERIFY(panel.ShownCameras().empty());
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::CamerasPanelTest)
#include "cameras_panel_test.moc"
