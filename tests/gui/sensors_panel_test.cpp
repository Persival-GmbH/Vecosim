// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/sensors_panel.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include "gui/collapsible_section.h"
#include "gui/sensor_section.h"

Q_DECLARE_METATYPE(vecosim::visualization::PointCloudId)

namespace vecosim::gui {

namespace {

using visualization::PointChannel;
using visualization::PointCloudId;
using visualization::PointCloudKind;
using visualization::PointCloudStyle;

const PointCloudId kLidar3 {PointCloudKind::kLidarDetection, 3};
const PointCloudId kLidar1 {PointCloudKind::kLidarDetection, 1};
const PointCloudId kRadar0 {PointCloudKind::kRadarDetection, 0};
const PointCloudId kLidarReflection2 {PointCloudKind::kLidarReflection, 2};

QStringList Titles(const SensorsPanel& panel) {
    QStringList titles;
    for (const SensorSection* section : panel.Sections()) {
        titles << section->Title();
    }
    return titles;
}

QLineEdit* RangeEdit(const SensorSection& section, const int index) { return section.findChildren<QLineEdit*>().at(index); }

QPushButton* ColorButton(const SensorSection& section) { return section.findChild<QPushButton*>(); }

QLabel* LabelWithText(const SensorSection& section, const QString& text) {
    for (auto* label : section.findChildren<QLabel*>()) {
        if (label->text() == text) {
            return label;
        }
    }
    return nullptr;
}

}  // namespace

class SensorsPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void ListsTheSectionsByKindAndSensorId() {
        SensorsPanel panel;

        panel.ShowSensors({kLidarReflection2, kRadar0, kLidar3, kLidar1}, false);

        QCOMPARE(Titles(panel), (QStringList {QStringLiteral("Lidar detection 1"), QStringLiteral("Lidar detection 3"), QStringLiteral("Radar detection 0"),
                                              QStringLiteral("Lidar reflection 2")}));
    }

    // The sensors of a live run are grouped by stream; sensors with the same ID in two streams do not collide.
    static void GroupsTheSensorsOfLiveStreamsByStream() {
        SensorsPanel panel;
        const PointCloudId first {PointCloudKind::kLidarDetection, 0, "lidar.OSMPSensorDataOut"};
        const PointCloudId second {PointCloudKind::kLidarDetection, 0, "camera.OSMPSensorDataOut"};
        const PointCloudId second_radar {PointCloudKind::kRadarDetection, 1, "camera.OSMPSensorDataOut"};

        panel.ShowSensors({first, second_radar}, false);
        panel.ShowSensors({second}, false);

        QCOMPARE(panel.Styles().size(), std::size_t {3});
        const auto groups = panel.StreamGroups();
        QCOMPARE(groups.size(), std::size_t {2});
        QCOMPARE(groups[0]->Title(), QStringLiteral("camera.OSMPSensorDataOut"));
        QCOMPARE(groups[1]->Title(), QStringLiteral("lidar.OSMPSensorDataOut"));
        QVERIFY(groups[0]->IsExpanded());
        QCOMPARE(Titles(panel), (QStringList {QStringLiteral("Lidar detection 0"), QStringLiteral("Radar detection 1"), QStringLiteral("Lidar detection 0")}));
        const auto sections = panel.Sections();
        QVERIFY(groups[0]->isAncestorOf(sections[0]));
        QVERIFY(groups[0]->isAncestorOf(sections[1]));
        QVERIFY(groups[1]->isAncestorOf(sections[2]));
        // The order on screen within a group follows the kinds.
        auto* layout = groups[0]->Content()->layout();
        QCOMPARE(layout->indexOf(sections[0]), 0);
        QCOMPARE(layout->indexOf(sections[1]), 1);

        panel.Reset(true);
        QVERIFY(panel.StreamGroups().empty());
        QVERIFY(panel.Sections().empty());
    }

    static void ListsTraceSensorsWithoutGroups() {
        SensorsPanel panel;

        panel.ShowSensors({kLidar3, kRadar0}, false);

        QVERIFY(panel.StreamGroups().empty());
        for (const SensorSection* section : panel.Sections()) {
            QCOMPARE(section->parentWidget(), &panel);
        }
    }

    static void AddsSensorsThatAppearLaterAndKeepsThoseThatDisappear() {
        SensorsPanel panel;
        const QSignalSpy added(&panel, &SensorsPanel::StylesChanged);

        panel.ShowSensors({kLidar3}, false);
        panel.ShowSensors({kLidar3}, false);
        panel.ShowSensors({kLidar1}, false);

        QCOMPARE(Titles(panel), (QStringList {QStringLiteral("Lidar detection 1"), QStringLiteral("Lidar detection 3")}));
        QCOMPARE(added.count(), 2);
        QCOMPARE(panel.Styles().size(), std::size_t {2});
    }

    static void ResetRemovesAllSections() {
        SensorsPanel panel;
        panel.ShowSensors({kLidar3, kRadar0}, false);

        const QSignalSpy changed(&panel, &SensorsPanel::StylesChanged);

        panel.Reset(true);

        QCOMPARE(changed.count(), 1);
        QVERIFY(panel.Styles().empty());
        QVERIFY(panel.Sections().empty());
        QVERIFY(panel.findChildren<SensorSection*>().isEmpty());
    }

    static void NewSectionsTakeTheirStyleFromTheProvider() {
        SensorsPanel panel;
        panel.SetStyleProvider([](const PointCloudId& id) {
            PointCloudStyle style = visualization::DefaultStyle(id.kind);
            style.size_pixels = static_cast<float>(id.sensor_id) + 1.0F;
            return style;
        });

        panel.ShowSensors({kLidar3}, false);

        QCOMPARE(panel.Styles().at(kLidar3).size_pixels, 4.0F);
    }

    static void ShowsTheMessageOnlyForSensorDataWithoutSensors() {
        SensorsPanel panel;
        panel.Reset(true);
        QVERIFY(!panel.IsNoSensorMessageShown());  // nothing shown yet

        panel.ShowSensors({}, false);
        QVERIFY(panel.IsNoSensorMessageShown());

        panel.ShowSensors({kLidarReflection2}, false);
        QVERIFY(!panel.IsNoSensorMessageShown());

        panel.Reset(true);
        panel.ShowSensors({}, true);
        QVERIFY(!panel.IsNoSensorMessageShown());  // a camera or detected objects count

        panel.Reset(false);
        panel.ShowSensors({}, false);
        QVERIFY(!panel.IsNoSensorMessageShown());  // not a SensorData trace
        const auto labels = panel.findChildren<QLabel*>();
        QVERIFY(std::any_of(labels.cbegin(), labels.cend(), [](const QLabel* label) { return label->text() == QStringLiteral("Neither camera, lidar nor radar available."); }));
    }

    static void ForwardsStyleChanges() {
        SensorsPanel panel;
        panel.ShowSensors({kLidar3}, false);
        const QSignalSpy changed(&panel, &SensorsPanel::StyleChanged);

        panel.Sections().front()->findChild<QCheckBox*>()->setChecked(false);

        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).value<PointCloudId>(), kLidar3);
        QVERIFY(!panel.Styles().at(kLidar3).visible);
    }

    static void SectionsAreCollapsedAndExpandOnAClick() {
        const SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));
        QVERIFY(!section.IsExpanded());
        QVERIFY(section.Content()->isHidden());

        section.findChild<QToolButton*>()->click();

        QVERIFY(section.IsExpanded());
        QVERIFY(!section.Content()->isHidden());
    }

    static void HasTheRowsOfADetectionSection() {
        const SensorSection section(kRadar0, visualization::DefaultStyle(kRadar0.kind));

        QCOMPARE(section.findChild<QCheckBox*>()->text(), QStringLiteral("Show detections"));
        const auto* channels = section.findChildren<QComboBox*>().at(0);
        QCOMPARE(channels->count(), 4);
        QCOMPARE(channels->itemText(1), QStringLiteral("RCS"));
        QCOMPARE(channels->currentText(), QStringLiteral("RCS"));
        QCOMPARE(section.findChildren<QComboBox*>().at(1)->currentText(), QStringLiteral("Circle"));
        QCOMPARE(section.findChild<QDoubleSpinBox*>()->value(), 5.0);
        QCOMPARE(section.findChild<QDoubleSpinBox*>()->minimum(), 0.1);
        QCOMPARE(section.findChild<QDoubleSpinBox*>()->maximum(), 100.0);
        QCOMPARE(RangeEdit(section, 0)->placeholderText(), QStringLiteral("auto"));
        for (const char* text : {"Enable:", "Color channel:", "Color:", "Value range:", "Size:", "Shape:"}) {
            QVERIFY2(LabelWithText(section, QString::fromLatin1(text)) != nullptr, text);
        }
    }

    static void ReflectionSectionsShowReflections() {
        const SensorSection section(kLidarReflection2, visualization::DefaultStyle(kLidarReflection2.kind));

        QCOMPARE(section.findChild<QCheckBox*>()->text(), QStringLiteral("Show reflections"));
        QCOMPARE(section.findChildren<QComboBox*>().at(0)->currentText(), QStringLiteral("Signal strength"));
    }

    static void ShowsTheColorForSensorIdAndTheRangeForValueChannels() {
        const SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));
        auto* channels = section.findChildren<QComboBox*>().at(0);

        QVERIFY(ColorButton(section)->isHidden());
        QVERIFY(RangeEdit(section, 0)->isVisibleTo(section.Content()));

        channels->setCurrentIndex(channels->findText(QStringLiteral("Sensor ID")));
        QVERIFY(!ColorButton(section)->isHidden());
        QVERIFY(!RangeEdit(section, 0)->isVisibleTo(section.Content()));
        QCOMPARE(section.Style().channel, PointChannel::kSensorId);

        channels->setCurrentIndex(channels->findText(QStringLiteral("Object ID")));
        QVERIFY(ColorButton(section)->isHidden());
        QVERIFY(!RangeEdit(section, 1)->isVisibleTo(section.Content()));
    }

    static void SetsTheSolidColor() {
        SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));
        const QSignalSpy changed(&section, &SensorSection::StyleChanged);

        section.SetSolidColor(QColor(255, 0, 0));
        section.SetSolidColor(QColor());  // a canceled dialog

        QCOMPARE(changed.count(), 1);
        QCOMPARE(section.Style().color, glm::vec3(1.0F, 0.0F, 0.0F));
    }

    static void EmptyBoundsAreAutoAndBoundsPushEachOther() {
        const SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));
        QLineEdit* minimum = RangeEdit(section, 0);
        QLineEdit* maximum = RangeEdit(section, 1);

        maximum->setText(QStringLiteral("10"));
        emit maximum->editingFinished();
        QCOMPARE(section.Style().RangeOf(PointChannel::kIntensity), (visualization::RangeSetting {std::nullopt, 10.0}));

        minimum->setText(QStringLiteral("20"));
        emit minimum->editingFinished();
        QCOMPARE(section.Style().RangeOf(PointChannel::kIntensity), (visualization::RangeSetting {20.0, 20.0}));
        QCOMPARE(maximum->text(), QStringLiteral("20"));

        maximum->setText(QStringLiteral("5"));
        emit maximum->editingFinished();
        QCOMPARE(section.Style().RangeOf(PointChannel::kIntensity), (visualization::RangeSetting {5.0, 5.0}));

        minimum->setText(QString());
        maximum->setText(QString());
        emit maximum->editingFinished();
        QVERIFY(section.Style().ranges.empty());

        minimum->setText(QStringLiteral("abc"));
        emit minimum->editingFinished();
        QVERIFY(minimum->text().isEmpty());  // replaced by the last valid value
    }

    static void TheRangeBelongsToTheSelectedChannel() {
        const SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));
        auto* channels = section.findChildren<QComboBox*>().at(0);
        RangeEdit(section, 0)->setText(QStringLiteral("1"));
        emit RangeEdit(section, 0)->editingFinished();

        channels->setCurrentIndex(channels->findText(QStringLiteral("Reflectivity")));
        QVERIFY(RangeEdit(section, 0)->text().isEmpty());

        channels->setCurrentIndex(channels->findText(QStringLiteral("Intensity")));
        QCOMPARE(RangeEdit(section, 0)->text(), QStringLiteral("1"));
    }

    static void SizeAndShapeChangeTheStyle() {
        const SensorSection section(kLidar3, visualization::DefaultStyle(kLidar3.kind));

        section.findChild<QDoubleSpinBox*>()->setValue(12.5);
        section.findChildren<QComboBox*>().at(1)->setCurrentIndex(4);

        QCOMPARE(section.Style().size_pixels, 12.5F);
        QCOMPARE(section.Style().shape, visualization::PointShape::kStar);
        QCOMPARE(section.findChildren<QComboBox*>().at(1)->currentText(), QStringLiteral("Star"));
    }

    static void AStoredChannelTheKindLacksFallsBackToTheDefault() {
        PointCloudStyle style = visualization::DefaultStyle(kRadar0.kind);
        style.channel = PointChannel::kIntensity;

        const SensorSection section(kRadar0, style);

        QCOMPARE(section.Style().channel, PointChannel::kRcs);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SensorsPanelTest)
#include "sensors_panel_test.moc"
