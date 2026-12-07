// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/visualizing_elements_panel.h"

#include <algorithm>

#include <QCheckBox>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>

namespace vecosim::gui {

namespace {

QCheckBox* CheckBox(const VisualizingElementsPanel& panel, const QString& text) {
    for (auto* box : panel.findChildren<QCheckBox*>()) {
        if (box->text() == text) {
            return box;
        }
    }
    return nullptr;
}

}  // namespace

class VisualizingElementsPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void HasTheElementsInOrder() {
        const VisualizingElementsPanel panel;

        const auto boxes = panel.findChildren<QCheckBox*>();
        const QStringList expected {QStringLiteral("Stationary environment"), QStringLiteral("Lanes"),
                                    QStringLiteral("Lane boundaries"),        QStringLiteral("Stationary objects"),
                                    QStringLiteral("Moving objects"),         QStringLiteral("Environmental effects"),
                                    QStringLiteral("Coordinate systems"),     QStringLiteral("Short information")};
        QCOMPARE(boxes.size(), expected.size());
        for (int i = 0; i < expected.size(); ++i) {
            QCOMPARE(boxes.at(i)->text(), expected.at(i));
            QVERIFY(!boxes.at(i)->toolTip().isEmpty());
        }
        const auto labels = panel.findChildren<QLabel*>();
        QVERIFY(std::any_of(labels.cbegin(), labels.cend(), [](const QLabel* label) { return label->text() == QStringLiteral("Ground truth:"); }));
    }

    static void ShowsDefaultOptions() {
        const VisualizingElementsPanel panel;

        QVERIFY(panel.Options() == visualization::SceneVisibility {});
        QVERIFY(CheckBox(panel, QStringLiteral("Coordinate systems"))->isChecked());
        QVERIFY(CheckBox(panel, QStringLiteral("Moving objects"))->isChecked());
        QVERIFY(!CheckBox(panel, QStringLiteral("Lanes"))->isChecked());
        QVERIFY(!CheckBox(panel, QStringLiteral("Lane boundaries"))->isChecked());
        QVERIFY(!CheckBox(panel, QStringLiteral("Short information"))->isChecked());
        QVERIFY(CheckBox(panel, QStringLiteral("Environmental effects"))->isChecked());
    }

    static void EnvironmentalEffectsToolTipExplainsTheSkyOverride() {
        const VisualizingElementsPanel panel;

        const QString tool_tip = CheckBox(panel, QStringLiteral("Environmental effects"))->toolTip();

        QVERIFY(tool_tip.contains(QStringLiteral("cloud cover")));
        QVERIFY(tool_tip.contains(QStringLiteral("overriding the one chosen in the settings")));
    }

    static void EmitsTheEnvironmentalEffectsOption() {
        const VisualizingElementsPanel panel;
        const QSignalSpy changed(&panel, &VisualizingElementsPanel::OptionsChanged);

        CheckBox(panel, QStringLiteral("Environmental effects"))->setChecked(false);

        QCOMPARE(changed.count(), 1);
        QVERIFY(!changed.at(0).at(0).value<visualization::SceneVisibility>().environmental_effects);
        QVERIFY(!panel.Options().environmental_effects);
    }

    static void EmitsTheChangedOption() {
        const VisualizingElementsPanel panel;
        const QSignalSpy changed(&panel, &VisualizingElementsPanel::OptionsChanged);

        CheckBox(panel, QStringLiteral("Lane boundaries"))->setChecked(true);

        QCOMPARE(changed.count(), 1);
        QVERIFY(changed.at(0).at(0).value<visualization::SceneVisibility>().lane_boundaries);
        QVERIFY(panel.Options().lane_boundaries);
    }

    static void ShortInformationNeedsMovingObjects() {
        const VisualizingElementsPanel panel;
        auto* short_information = CheckBox(panel, QStringLiteral("Short information"));
        QVERIFY(short_information->isEnabled());

        CheckBox(panel, QStringLiteral("Moving objects"))->setChecked(false);
        QVERIFY(!short_information->isEnabled());

        CheckBox(panel, QStringLiteral("Moving objects"))->setChecked(true);
        QVERIFY(short_information->isEnabled());
    }

    static void SetOptionsDoesNotEmit() {
        VisualizingElementsPanel panel;
        const QSignalSpy changed(&panel, &VisualizingElementsPanel::OptionsChanged);
        visualization::SceneVisibility options;
        options.stationary_environment = false;
        options.lanes = true;
        options.lane_boundaries = true;
        options.stationary_objects = false;
        options.moving_objects = false;
        options.coordinate_systems = false;
        options.short_information = true;
        options.environmental_effects = false;

        panel.SetOptions(options);

        QCOMPARE(changed.count(), 0);
        QVERIFY(panel.Options() == options);
        QVERIFY(!CheckBox(panel, QStringLiteral("Short information"))->isEnabled());
    }

    static void IgnoresTheBoundingBoxes() {
        VisualizingElementsPanel panel;
        visualization::SceneVisibility options;
        options.bounding_boxes = true;

        panel.SetOptions(options);

        QVERIFY(!panel.Options().bounding_boxes);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::VisualizingElementsPanelTest)
#include "visualizing_elements_panel_test.moc"
