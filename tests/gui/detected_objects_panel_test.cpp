// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/detected_objects_panel.h"

#include <QCheckBox>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include "gui/detected_object_section.h"

Q_DECLARE_METATYPE(vecosim::visualization::DetectedObjectOptions)

namespace vecosim::gui {

namespace {

using visualization::DetectedObjectKind;
using visualization::DetectedObjectOptions;

visualization::DetectedObjectOptions LastOptions(const QSignalSpy& spy) { return spy.last().at(0).value<DetectedObjectOptions>(); }

}  // namespace

class DetectedObjectsPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void SectionsAreHiddenUntilAFrameHasObjectsOfTheirKind() {
        DetectedObjectsPanel panel;
        DetectedObjectSection* moving = panel.Section(DetectedObjectKind::kMoving);
        DetectedObjectSection* stationary = panel.Section(DetectedObjectKind::kStationary);
        QVERIFY(moving->isHidden());
        QVERIFY(stationary->isHidden());

        panel.ShowDetectedObjects({false, true});
        QVERIFY(moving->isHidden());
        QVERIFY(!stationary->isHidden());

        // A section stays while later frames have no objects of its kind.
        panel.ShowDetectedObjects({true, false});
        QVERIFY(!moving->isHidden());
        QVERIFY(!stationary->isHidden());

        panel.Reset();
        QVERIFY(moving->isHidden());
        QVERIFY(stationary->isHidden());
    }

    static void TheMovingSectionComesFirst() {
        const DetectedObjectsPanel panel;

        QCOMPARE(panel.Section(DetectedObjectKind::kMoving)->Title(), QStringLiteral("Detected moving objects"));
        QCOMPARE(panel.Section(DetectedObjectKind::kStationary)->Title(), QStringLiteral("Detected stationary objects"));
        QVERIFY(panel.layout()->indexOf(panel.Section(DetectedObjectKind::kMoving)) < panel.layout()->indexOf(panel.Section(DetectedObjectKind::kStationary)));
    }

    static void SectionsHaveTheShowAndColorRows() {
        const DetectedObjectsPanel panel;
        const DetectedObjectSection* section = panel.Section(DetectedObjectKind::kMoving);

        QVERIFY(!section->IsExpanded());
        QCOMPARE(section->findChild<QCheckBox*>()->text(), QStringLiteral("Show detected objects"));
        QVERIFY(section->findChild<QCheckBox*>()->isChecked());
        QCOMPARE(section->findChild<QPushButton*>()->text(), QStringLiteral("Set Color"));
        QStringList labels;
        for (const auto* label : section->findChildren<QLabel*>()) {
            labels << label->text();
        }
        QCOMPARE(labels, (QStringList {QStringLiteral("Enable:"), QStringLiteral("Color:")}));
        QCOMPARE(section->findChild<QCheckBox*>()->focusPolicy(), Qt::NoFocus);
        QCOMPARE(section->findChild<QPushButton*>()->focusPolicy(), Qt::NoFocus);
    }

    static void StartsWithTheDefaultOptions() {
        const DetectedObjectsPanel panel;

        QVERIFY(panel.Options() == DetectedObjectOptions {});
    }

    static void TogglingShowEmitsTheOptions() {
        const DetectedObjectsPanel panel;
        const QSignalSpy changed(&panel, &DetectedObjectsPanel::OptionsChanged);

        panel.Section(DetectedObjectKind::kStationary)->findChild<QCheckBox*>()->click();

        QCOMPARE(changed.count(), 1);
        QVERIFY(!LastOptions(changed).stationary.visible);
        QVERIFY(LastOptions(changed).moving.visible);
        QVERIFY(!panel.Options().stationary.visible);
    }

    static void ChoosingAColorEmitsTheOptions() {
        const DetectedObjectsPanel panel;
        const QSignalSpy changed(&panel, &DetectedObjectsPanel::OptionsChanged);

        panel.Section(DetectedObjectKind::kMoving)->SetColor(QColor(0, 0, 255));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(LastOptions(changed).moving.color, glm::vec3(0.0F, 0.0F, 1.0F));

        // A canceled color dialog changes nothing.
        panel.Section(DetectedObjectKind::kMoving)->SetColor(QColor());
        QCOMPARE(changed.count(), 1);
    }

    static void SetOptionsShowsThemWithoutEmitting() {
        DetectedObjectsPanel panel;
        const QSignalSpy changed(&panel, &DetectedObjectsPanel::OptionsChanged);
        DetectedObjectOptions options;
        options.moving.visible = false;
        options.stationary.color = glm::vec3(0.0F, 1.0F, 0.0F);

        panel.SetOptions(options);

        QCOMPARE(changed.count(), 0);
        QVERIFY(panel.Options() == options);
        QVERIFY(!panel.Section(DetectedObjectKind::kMoving)->findChild<QCheckBox*>()->isChecked());
    }

    static void ResetKeepsTheOptions() {
        DetectedObjectsPanel panel;
        panel.Section(DetectedObjectKind::kMoving)->SetColor(QColor(0, 255, 0));

        panel.Reset();

        QCOMPARE(panel.Options().moving.color, glm::vec3(0.0F, 1.0F, 0.0F));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::DetectedObjectsPanelTest)
#include "detected_objects_panel_test.moc"
