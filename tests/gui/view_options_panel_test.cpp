// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/view_options_panel.h"

#include <algorithm>

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QSlider>
#include <QTest>
#include <QWheelEvent>

namespace vecosim::gui {

namespace {

QRadioButton* ModeButton(const ViewOptionsPanel& panel, const QString& text) {
    for (auto* button : panel.findChildren<QRadioButton*>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

bool HasLabel(const ViewOptionsPanel& panel, const QString& text) {
    const auto labels = panel.findChildren<QLabel*>();
    return std::any_of(labels.cbegin(), labels.cend(), [&text](const QLabel* label) { return label->text() == text; });
}

}  // namespace

class ViewOptionsPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void HasTheControlsInOrder() {
        const ViewOptionsPanel panel;

        const auto buttons = panel.findChildren<QRadioButton*>();
        const QStringList expected {QStringLiteral("First person"), QStringLiteral("Pan && rotate"), QStringLiteral("Track object")};
        QCOMPARE(buttons.size(), expected.size());
        for (int i = 0; i < expected.size(); ++i) {
            QCOMPARE(buttons.at(i)->text(), expected.at(i));
            QVERIFY(!buttons.at(i)->toolTip().isEmpty());
        }
        QVERIFY(buttons.at(0)->toolTip().contains(QStringLiteral("W, A, S, D keys")));
        QVERIFY(HasLabel(panel, QStringLiteral("View mode:")));
        QVERIFY(HasLabel(panel, QStringLiteral("ID:")));
        QVERIFY(HasLabel(panel, QStringLiteral("Moving speed:")));
        auto* reset = panel.findChild<QPushButton*>();
        QCOMPARE(reset->text(), QStringLiteral("Reset"));
        QCOMPARE(reset->toolTip(), QStringLiteral("Reset the view to the default position"));
        auto* speed = panel.findChild<QSlider*>();
        QCOMPARE(speed->minimum(), 1);
        QCOMPARE(speed->maximum(), 100);
        QCOMPARE(speed->tickInterval(), 20);
    }

    static void ShowsTheDefaultSettings() {
        const ViewOptionsPanel panel;

        QCOMPARE(panel.Settings().mode, scene::CameraMode::kTrackObject);
        QCOMPARE(panel.Settings().speed, 1.0F);
        QVERIFY(ModeButton(panel, QStringLiteral("Track object"))->isChecked());
        QCOMPARE(panel.findChild<QSlider*>()->value(), 100);
    }

    static void NoControlTakesTheKeyboardFocus() {
        const ViewOptionsPanel panel;

        QList<const QWidget*> controls;
        for (const auto* button : panel.findChildren<QAbstractButton*>()) {
            controls.append(button);
        }
        controls.append(panel.findChild<QComboBox*>());
        controls.append(panel.findChild<QSlider*>());
        QCOMPARE(controls.size(), 6);
        for (const auto* control : controls) {
            QVERIFY2(control->focusPolicy() == Qt::NoFocus, control->metaObject()->className());
        }
    }

    static void ShowsTheObjectChoiceOnlyForTrackObject() {
        ViewOptionsPanel panel;
        auto* choice = panel.findChild<QComboBox*>();
        QVERIFY(!choice->parentWidget()->isHidden());

        ModeButton(panel, QStringLiteral("Pan && rotate"))->setChecked(true);
        QVERIFY(choice->parentWidget()->isHidden());

        panel.SetSettings({scene::CameraMode::kTrackObject, 1.0F});
        QVERIFY(!choice->parentWidget()->isHidden());
    }

    static void EmitsModeChangesOnce() {
        const ViewOptionsPanel panel;
        const QSignalSpy spy(&panel, &ViewOptionsPanel::ModeChanged);

        ModeButton(panel, QStringLiteral("First person"))->setChecked(true);

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).value<scene::CameraMode>(), scene::CameraMode::kFirstPerson);
        QCOMPARE(panel.Settings().mode, scene::CameraMode::kFirstPerson);
    }

    static void EmitsSpeedChanges() {
        const ViewOptionsPanel panel;
        const QSignalSpy spy(&panel, &ViewOptionsPanel::SpeedChanged);

        panel.findChild<QSlider*>()->setValue(25);

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toFloat(), 0.25F);
        QCOMPARE(panel.Settings().speed, 0.25F);
    }

    static void SetSettingsEmitsNothing() {
        ViewOptionsPanel panel;
        const QSignalSpy modes(&panel, &ViewOptionsPanel::ModeChanged);
        const QSignalSpy speeds(&panel, &ViewOptionsPanel::SpeedChanged);

        panel.SetSettings({scene::CameraMode::kPanAndRotate, 0.5F});

        QCOMPARE(modes.count(), 0);
        QCOMPARE(speeds.count(), 0);
        QVERIFY(ModeButton(panel, QStringLiteral("Pan && rotate"))->isChecked());
        QCOMPARE(panel.findChild<QSlider*>()->value(), 50);
    }

    static void ResetButtonRequestsAReset() {
        const ViewOptionsPanel panel;
        const QSignalSpy spy(&panel, &ViewOptionsPanel::ResetRequested);

        QTest::mouseClick(panel.findChild<QPushButton*>(), Qt::LeftButton);

        QCOMPARE(spy.count(), 1);
    }

    static void ListsTheTrackingTargets() {
        ViewOptionsPanel panel;
        auto* choice = panel.findChild<QComboBox*>();
        const QSignalSpy spy(&panel, &ViewOptionsPanel::TrackedObjectChanged);

        panel.SetTrackingTargets({{4, false, true}, {12, true, true}, {7, false, false}}, 12);

        QCOMPARE(choice->count(), 3);
        QCOMPARE(choice->itemText(0), QStringLiteral("4"));
        QCOMPARE(choice->itemText(1), QStringLiteral("12 (host)"));
        QCOMPARE(choice->itemText(2), QStringLiteral("7 (not in frame)"));
        QCOMPARE(choice->currentIndex(), 1);
        QCOMPARE(spy.count(), 0);
    }

    static void UpdatesTheMarksInPlace() {
        ViewOptionsPanel panel;
        auto* choice = panel.findChild<QComboBox*>();
        panel.SetTrackingTargets({{4, false, true}, {12, true, true}}, 4);

        panel.SetTrackingTargets({{4, false, false}, {12, true, true}}, 4);

        QCOMPARE(choice->itemText(0), QStringLiteral("4 (not in frame)"));
        QCOMPARE(choice->currentIndex(), 0);
    }

    static void EmitsTheChosenObject() {
        ViewOptionsPanel panel;
        auto* choice = panel.findChild<QComboBox*>();
        panel.SetTrackingTargets({{4, false, true}, {12, true, true}}, 12);
        const QSignalSpy spy(&panel, &ViewOptionsPanel::TrackedObjectChanged);

        emit choice->activated(0);

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).value<std::uint64_t>(), 4U);
    }

    static void WheelDoesNotChangeTheSpeed() {
        const ViewOptionsPanel panel;
        auto* speed = panel.findChild<QSlider*>();
        speed->setValue(50);
        QWheelEvent wheel(QPointF(5.0, 5.0), QPointF(5.0, 5.0), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);

        QApplication::sendEvent(speed, &wheel);

        QCOMPARE(speed->value(), 50);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::ViewOptionsPanelTest)
#include "view_options_panel_test.moc"
