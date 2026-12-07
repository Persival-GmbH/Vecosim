// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/settings_dialog.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

namespace vecosim::gui {

namespace {

constexpr int kMaxSamples = 8;

QPushButton* Button(const SettingsDialog& dialog, const QString& name) {
    for (auto* button : dialog.findChildren<QPushButton*>()) {
        if (button->accessibleName() == name || button->text() == name) {
            return button;
        }
    }
    return nullptr;
}

QCheckBox* CheckBox(const SettingsDialog& dialog, const QString& text) {
    for (auto* check_box : dialog.findChildren<QCheckBox*>()) {
        if (check_box->text() == text) {
            return check_box;
        }
    }
    return nullptr;
}

bool HasLabelContaining(const SettingsDialog& dialog, const QString& text) {
    const auto labels = dialog.findChildren<QLabel*>();
    return std::any_of(labels.begin(), labels.end(), [&text](const QLabel* label) { return label->text().contains(text); });
}

// Combo boxes in page order: sky options, anti-aliasing, shadow.
QComboBox* Combo(const SettingsDialog& dialog, const int index) { return dialog.findChildren<QComboBox*>().at(index); }

}  // namespace

class SettingsDialogTest : public QObject {
    Q_OBJECT

   private slots:

    static void ShowsGroupsAsBefore() {
        const SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);

        QCOMPARE(dialog.windowTitle(), QStringLiteral("Settings"));
        QStringList titles;
        for (const auto* group : dialog.findChildren<QGroupBox*>()) {
            titles << group->title();
        }
        QCOMPARE(titles.size(), 5);
        for (const auto& title : {QStringLiteral("Ambient, Direction and View Point Lighting"), QStringLiteral("Sky"), QStringLiteral("Performance"),
                                  QStringLiteral("OpenMATERIAL 3D files related warnings"), QStringLiteral("3D asset related warnings")}) {
            QVERIFY2(titles.contains(title), qPrintable(title));
        }
        QCOMPARE(dialog.findChild<QListWidget*>()->item(0)->text(), QStringLiteral("Visualization"));
        QCOMPARE(dialog.findChild<QListWidget*>()->item(1)->text(), QStringLiteral("Warnings"));
    }

    static void ShowsGivenOptions() {
        visualization::RenderOptions options;
        options.light_intensity = 12.5F;
        options.sky = visualization::Sky::kPartiallyCloudy;
        options.anti_aliasing_samples = 4;
        options.shadows = visualization::ShadowQuality::kHigh;

        const SettingsDialog dialog(options, visualization::WarningOptions {}, kMaxSamples);

        QVERIFY(dialog.Options() == options);
        QCOMPARE(Combo(dialog, 0)->currentText(), QStringLiteral("Partially Cloudy"));
        QCOMPARE(Combo(dialog, 1)->currentText(), QStringLiteral("4x"));
        QCOMPARE(Combo(dialog, 2)->currentText(), QStringLiteral("High"));
    }

    static void OffersAntiAliasingUpToTheGpuLimit() {
        visualization::RenderOptions options;
        options.anti_aliasing_samples = 16;

        const SettingsDialog dialog(options, visualization::WarningOptions {}, kMaxSamples);

        auto* anti_aliasing = Combo(dialog, 1);
        QCOMPARE(anti_aliasing->count(), 4);
        QCOMPARE(anti_aliasing->itemText(0), QStringLiteral("Off"));
        QCOMPARE(anti_aliasing->itemText(3), QStringLiteral("8x"));
        QCOMPARE(anti_aliasing->currentText(), QStringLiteral("8x"));
    }

    static void KeepsUnsupportedAntiAliasingUntilChanged() {
        visualization::RenderOptions options;
        options.anti_aliasing_samples = 16;
        const SettingsDialog dialog(options, visualization::WarningOptions {}, 1);  // limit not known, e.g. before the 3D view is initialized

        Combo(dialog, 2)->setCurrentIndex(3);  // another setting: shadow
        QCOMPARE(dialog.Options().anti_aliasing_samples, 16);

        const SettingsDialog limited(options, visualization::WarningOptions {}, kMaxSamples);
        Combo(limited, 1)->setCurrentIndex(1);
        QCOMPARE(limited.Options().anti_aliasing_samples, 2);
    }

    static void LightIntensityHasRangeAndStep() {
        const SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        auto* intensity = dialog.findChild<QDoubleSpinBox*>();

        QCOMPARE(intensity->minimum(), 0.0);
        QCOMPARE(intensity->maximum(), 100.0);
        QCOMPARE(intensity->singleStep(), 1.0);
        QCOMPARE(intensity->decimals(), 1);
        QCOMPARE(intensity->value(), 5.0);
    }

    static void AppliesChangesImmediately() {
        const SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        const QSignalSpy changed(&dialog, &SettingsDialog::OptionsChanged);

        Combo(dialog, 0)->setCurrentIndex(2);
        Combo(dialog, 1)->setCurrentIndex(0);
        Combo(dialog, 2)->setCurrentIndex(4);
        dialog.findChild<QDoubleSpinBox*>()->setValue(20.0);

        QCOMPARE(changed.count(), 4);
        const auto options = changed.last().at(0).value<visualization::RenderOptions>();
        QCOMPARE(options.sky, visualization::Sky::kFullyClouded);
        QCOMPARE(options.anti_aliasing_samples, 0);
        QCOMPARE(options.shadows, visualization::ShadowQuality::kUltra);
        QCOMPARE(options.light_intensity, 20.0F);
    }

    static void ChoosesColorsWithTheColorPicker() {
        SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        const QSignalSpy changed(&dialog, &SettingsDialog::OptionsChanged);
        QColor offered;
        dialog.SetColorPicker([&offered](const QColor& initial, QWidget* /*parent*/, const QString& /*title*/) {
            offered = initial;
            return QColor(255, 0, 0);
        });

        Button(dialog, QStringLiteral("Background Color"))->click();

        QCOMPARE(offered, QColor(0, 0, 0));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(dialog.Options().background_color, glm::vec3(1.0F, 0.0F, 0.0F));
        QCOMPARE(dialog.Options().light_color, glm::vec3(1.0F));
    }

    static void ShowsTheWarningsAsBefore() {
        visualization::WarningOptions warnings;
        warnings.invalid_material_mapping_files = false;
        const SettingsDialog dialog(visualization::RenderOptions {}, warnings, kMaxSamples);

        QVERIFY(dialog.Warnings() == warnings);
        QCOMPARE(CheckBox(dialog, QStringLiteral("Asset file (.xoma) warnings"))->parentWidget()->property("title").toString(),
                 QStringLiteral("OpenMATERIAL 3D files related warnings"));
        QVERIFY(CheckBox(dialog, QStringLiteral("Asset file (.xoma) warnings"))->isChecked());
        QVERIFY(!CheckBox(dialog, QStringLiteral("MaterialMapping file (.xomm) warnings"))->isChecked());
        QVERIFY(CheckBox(dialog, QStringLiteral("Material file (.xomp) warnings"))->isChecked());
        QCOMPARE(CheckBox(dialog, QStringLiteral("Missing or corrupted OpenMATERIAL 3D material"))->parentWidget()->property("title").toString(),
                 QStringLiteral("3D asset related warnings"));
        QVERIFY(HasLabelContaining(dialog, QStringLiteral("The XOMP file could not be opened, parsed, has an invalid schema or OpenMATERIAL 3D version.")));
        QVERIFY(HasLabelContaining(dialog, QStringLiteral("orange/black tiles")));
    }

    static void SwitchesWarningsImmediately() {
        const SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        const QSignalSpy changed(&dialog, &SettingsDialog::WarningOptionsChanged);
        const QSignalSpy options_changed(&dialog, &SettingsDialog::OptionsChanged);

        CheckBox(dialog, QStringLiteral("Material file (.xomp) warnings"))->click();
        CheckBox(dialog, QStringLiteral("Missing or corrupted OpenMATERIAL 3D material"))->click();

        QCOMPARE(changed.count(), 2);
        QCOMPARE(options_changed.count(), 0);
        const auto warnings = changed.last().at(0).value<visualization::WarningOptions>();
        QVERIFY(!warnings.invalid_material_files);
        QVERIFY(!warnings.missing_open_material);
        QVERIFY(warnings.invalid_asset_files);
    }

    static void EnablesAndDisablesAllWarnings() {
        const SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        const QSignalSpy changed(&dialog, &SettingsDialog::WarningOptionsChanged);

        Button(dialog, QStringLiteral("Disable all"))->click();
        QCOMPARE(changed.count(), 1);
        const auto disabled = dialog.Warnings();
        QVERIFY(!disabled.invalid_asset_files && !disabled.invalid_material_mapping_files && !disabled.invalid_material_files && !disabled.missing_open_material);

        Button(dialog, QStringLiteral("Disable all"))->click();
        QCOMPARE(changed.count(), 1);  // nothing changed

        Button(dialog, QStringLiteral("Enable all"))->click();
        QCOMPARE(changed.count(), 2);
        QVERIFY(dialog.Warnings() == visualization::WarningOptions {});
    }

    static void KeepsColorWhenPickerIsCanceled() {
        SettingsDialog dialog(visualization::RenderOptions {}, visualization::WarningOptions {}, kMaxSamples);
        const QSignalSpy changed(&dialog, &SettingsDialog::OptionsChanged);
        dialog.SetColorPicker([](const QColor& /*initial*/, QWidget* /*parent*/, const QString& /*title*/) { return QColor(); });

        Button(dialog, QStringLiteral("Light Color"))->click();

        QCOMPARE(changed.count(), 0);
        QCOMPARE(dialog.Options().light_color, glm::vec3(1.0F));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SettingsDialogTest)
#include "settings_dialog_test.moc"
