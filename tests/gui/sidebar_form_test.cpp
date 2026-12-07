// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/sidebar_form.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QObject>
#include <QTest>
#include <QWidget>

#include "gui/collapsible_section.h"

namespace vecosim::gui {

class SidebarFormTest : public QObject {
    Q_OBJECT

   private slots:

    static void ElidesALongTextAndShowsItInFullWhenThereIsRoom() {
        QWidget parent;
        auto* box = new QCheckBox(&parent);  // owned by parent
        const QString text = QStringLiteral("a.very.long.stream.name.of.a.component.OSMPSensorDataOut");
        sidebar_form::SetElidedText(box, text);
        parent.resize(2100, 40);
        parent.show();  // hidden widgets get their resize events only when shown
        QVERIFY(QTest::qWaitForWindowExposed(&parent));
        box->setGeometry(0, 0, 120, 30);
        QVERIFY(box->text().contains(QChar(0x2026)));
        QCOMPARE(box->toolTip(), text);
        QCOMPARE(box->accessibleName(), text);
        QCOMPARE(box->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);

        box->setGeometry(0, 0, 2000, 30);
        QCOMPARE(box->text(), text);
    }

    static void KeepsATooltipSetByTheCallerAndShowsAmpersandsLiterally() {
        QWidget parent;
        auto* box = new QCheckBox(&parent);  // owned by parent
        box->setToolTip(QStringLiteral("Explains the box"));
        sidebar_form::SetElidedText(box, QStringLiteral("A&B"));
        sidebar_form::SetElidedText(box, QStringLiteral("A&B"));  // again: one elider
        parent.resize(2100, 40);
        parent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&parent));
        box->setGeometry(0, 0, 2000, 30);
        QCOMPARE(box->toolTip(), QStringLiteral("Explains the box"));
        QCOMPARE(box->text(), QStringLiteral("A&&B"));
        QCOMPARE(box->children().size(), 1);
    }

    // Before a layout gives the button its width, the text is not shortened to Qt's default width of a new widget.
    static void KeepsTheFullTextUntilTheButtonIsLaidOut() {
        QWidget parent;
        auto* box = new QCheckBox(&parent);  // owned by parent
        const QString text(60, QLatin1Char('x'));
        sidebar_form::SetElidedText(box, text);
        QCOMPARE(box->text(), text);

        parent.resize(2100, 40);
        parent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&parent));
        box->setGeometry(0, 0, 120, 30);
        QVERIFY(box->text().contains(QChar(0x2026)));
    }

    // A name is shortened in the middle, so its beginning and its end, which tells names apart, stay visible.
    static void ElidesANameInTheMiddle() {
        QWidget parent;
        auto* name = new QCheckBox(&parent);  // owned by parent
        const QString text = QStringLiteral("esmini.OSMPSensorViewOut of the scenario player");
        sidebar_form::SetElidedText(name, text);
        parent.resize(2100, 40);
        parent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&parent));
        name->setGeometry(0, 0, 160, 30);

        QVERIFY(name->text().contains(QChar(0x2026)));
        QVERIFY(name->text().startsWith(QStringLiteral("esm")));
        QVERIFY(!name->text().endsWith(QChar(0x2026)));
        QCOMPARE(name->accessibleName(), text);
        QVERIFY(sidebar_form::IsElided(*name));
        const QCheckBox fixed(QStringLiteral("Show bounding boxes"));
        QVERIFY(!sidebar_form::IsElided(fixed));
    }

    static void ASectionKeepsItsFullTitle() {
        const QString title(200, QLatin1Char('x'));
        CollapsibleSection section(title);
        section.resize(150, 40);
        QCOMPARE(section.Title(), title);
    }

    static void FormsShareTheLabelColumnAndFitComboBoxes() {
        QWidget menu;
        auto* first = new QWidget(&menu);   // owned by menu
        auto* second = new QWidget(&menu);  // owned by menu
        auto* menu_layout = new QGridLayout(&menu);
        menu_layout->addWidget(first, 0, 0);
        menu_layout->addWidget(second, 1, 0);
        auto* short_box = new QComboBox(first);  // owned by first
        short_box->addItem(QStringLiteral("A"));
        auto* long_box = new QComboBox(second);  // owned by second
        long_box->addItem(QString(300, QLatin1Char('W')));
        sidebar_form::FitToColumn(short_box);
        sidebar_form::FitToColumn(long_box);
        sidebar_form::AddRow(sidebar_form::CreateForm(first), 0, QStringLiteral("Short:"), short_box);
        sidebar_form::AddRow(sidebar_form::CreateForm(second), 0, QStringLiteral("A much longer label than the column:"), long_box);
        menu.resize(400, 200);
        menu.show();
        QVERIFY(QTest::qWaitForWindowExposed(&menu));

        QCOMPARE(first->findChild<QLabel*>()->width(), sidebar_form::LabelColumnWidth(menu));
        QCOMPARE(second->findChild<QLabel*>()->width(), sidebar_form::LabelColumnWidth(menu));
        QCOMPARE(short_box->mapTo(&menu, QPoint()).x(), long_box->mapTo(&menu, QPoint()).x());
        QCOMPARE(short_box->width(), long_box->width());
        QVERIFY(menu.minimumSizeHint().width() < 400);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SidebarFormTest)
#include "sidebar_form_test.moc"
