// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/about_dialog.h"

#include <QDialogButtonBox>
#include <QPushButton>
#include <QTest>
#include <QTextBrowser>
#include <QTreeWidget>

#include "about/bundled_sensor_models.h"
#include "about/third_party_components.h"
#include "version.h"

namespace vecosim::gui {

namespace {

QString FromUtf8(const std::string& text) { return QString::fromStdString(text); }

// The first non-empty line of a license text, as it appears in the license view.
QString FirstLine(const std::string& license_file) {
    const auto lines = LoadLicenseText(license_file).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        if (!line.trimmed().isEmpty()) {
            return line.trimmed();
        }
    }
    return {};
}

}  // namespace

class AboutDialogTest : public QObject {
    Q_OBJECT

   private slots:

    static void EmbedsEveryLicenseText() {
        QVERIFY(!LoadLicenseText(about::kVecosimLicenseFile).isEmpty());
        for (const auto* list : {&about::ThirdPartyComponents(), &about::BundledSensorModels()}) {
            for (const auto& component : *list) {
                for (const auto& file : component.license_files) {
                    QVERIFY2(!LoadLicenseText(file).isEmpty(), file.c_str());
                }
            }
        }
        QVERIFY(LoadLicenseText("licenses/missing.txt").isEmpty());
    }

    static void ListsVecosimAndEveryComponent() {
        const AboutDialog dialog;
        const QTreeWidget* list = dialog.ComponentList();
        const auto& components = about::ThirdPartyComponents();

        // Vecosim, the components, the heading "Bundled sensor models" and the models.
        QCOMPARE(list->topLevelItemCount(), static_cast<int>(components.size() + about::BundledSensorModels().size()) + 2);
        QCOMPARE(list->topLevelItem(0)->text(0), QStringLiteral("Vecosim"));
        QCOMPARE(list->topLevelItem(0)->text(1), QString::fromLatin1(kVersion));
        QCOMPARE(list->topLevelItem(0)->text(2), QStringLiteral("MPL-2.0"));
        for (int row = 1; row <= static_cast<int>(components.size()); ++row) {
            const auto& component = components.at(static_cast<std::size_t>(row - 1));
            QCOMPARE(list->topLevelItem(row)->text(0), FromUtf8(component.name));
            QCOMPARE(list->topLevelItem(row)->text(2), FromUtf8(component.license));
        }
    }

    static void ListsTheBundledSensorModelsInASectionOfTheirOwn() {
        // The lidar is no third-party component, but its license must be visible.
        const AboutDialog dialog;
        QTreeWidget* list = dialog.ComponentList();
        QTreeWidgetItem* section = dialog.BundledModelsSection();
        QVERIFY(section != nullptr);
        QCOMPARE(section->text(0), QStringLiteral("Bundled sensor models"));
        QVERIFY(!section->flags().testFlag(Qt::ItemIsSelectable));
        const int section_row = list->indexOfTopLevelItem(section);
        QCOMPARE(section_row, static_cast<int>(about::ThirdPartyComponents().size()) + 1);

        const auto& models = about::BundledSensorModels();
        for (std::size_t index = 0; index < models.size(); ++index) {
            const auto& model = models[index];
            QTreeWidgetItem* item = list->topLevelItem(section_row + 1 + static_cast<int>(index));
            QVERIFY(item != nullptr);
            QCOMPARE(item->text(0), FromUtf8(model.name));
            QCOMPARE(item->text(1), FromUtf8(model.version));
            list->setCurrentItem(item);
            const QString shown = dialog.LicenseView()->toPlainText();
            QVERIFY2(shown.contains(FromUtf8(model.purpose)), model.name.c_str());
            for (const auto& file : model.license_files) {
                QVERIFY2(shown.contains(FirstLine(file)), file.c_str());
            }
        }
        QVERIFY(dialog.LicenseView()->toPlainText().contains(QStringLiteral("Lidar 32 Layer Sensor Model FMU")));
    }

    static void ShowsVecosimsLicenseFirst() {
        const AboutDialog dialog;
        QCOMPARE(dialog.ComponentList()->currentItem(), dialog.ComponentList()->topLevelItem(0));
        QVERIFY(dialog.LicenseView()->toPlainText().contains(QStringLiteral("Mozilla Public License Version 2.0")));
    }

    static void SelectingAComponentShowsItsLicenseText() {
        const AboutDialog dialog;
        QTreeWidget* list = dialog.ComponentList();
        const auto& components = about::ThirdPartyComponents();
        for (int row = 1; row <= static_cast<int>(components.size()); ++row) {
            const auto& component = components.at(static_cast<std::size_t>(row - 1));
            list->setCurrentItem(list->topLevelItem(row));
            const QString shown = dialog.LicenseView()->toPlainText();
            QVERIFY2(shown.contains(FromUtf8(component.purpose)), component.name.c_str());
            for (const auto& file : component.license_files) {
                QVERIFY2(shown.contains(FirstLine(file)), file.c_str());
            }
        }
    }

    static void ShowsTheQtVersionInUseWithItsSourceCode() {
        const AboutDialog dialog;
        QTreeWidget* list = dialog.ComponentList();
        const auto items = list->findItems(QStringLiteral("Qt"), Qt::MatchExactly);
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first()->text(1), QString::fromLatin1(qVersion()));

        list->setCurrentItem(items.first());
        const QString url = FromUtf8(about::QtSourceArchiveUrl(qVersion()));
        QVERIFY(!url.isEmpty());
        QVERIFY(dialog.LicenseView()->toHtml().contains(url));
        QVERIFY(dialog.LicenseView()->toPlainText().contains(QStringLiteral("GNU LESSER GENERAL PUBLIC LICENSE")));
        QVERIFY(dialog.LicenseView()->toPlainText().contains(QStringLiteral("GNU GENERAL PUBLIC LICENSE")));
    }

    static void OffersAboutQt() {
        const AboutDialog dialog;
        QVERIFY(dialog.findChild<QPushButton*>(QStringLiteral("about_qt_button")) != nullptr);
        QVERIFY(dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Close) != nullptr);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::AboutDialogTest)
#include "about_dialog_test.moc"
