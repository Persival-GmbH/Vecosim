// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/menu_scroll_area.h"

#include <QCheckBox>
#include <QLabel>
#include <QScrollBar>
#include <QTest>
#include <QVBoxLayout>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

// Room the area needs besides its content: the vertical scroll bar and the frame.
int Extra(const MenuScrollArea& area) { return area.verticalScrollBar()->sizeHint().width() + 2 * area.frameWidth(); }

}  // namespace

class MenuScrollAreaTest : public QObject {
    Q_OBJECT

   private slots:

    static void HasTheSidebarWidthAndScrollsOnlyVertically() {
        auto* menu = new QWidget();
        auto* layout = new QVBoxLayout(menu);
        layout->addWidget(new QLabel(QStringLiteral("A section of the menu"), menu));

        const MenuScrollArea area(menu);

        QCOMPARE(area.minimumWidth(), sidebar_form::SidebarWidth(area) + Extra(area));
        QCOMPARE(area.sizeHint().width(), area.minimumWidth());
        QCOMPARE(area.horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    }

    static void KeepsItsWidthWhenContentIsAdded() {
        auto* menu = new QWidget();
        auto* layout = new QVBoxLayout(menu);
        layout->addWidget(new QLabel(QStringLiteral("Short"), menu));
        MenuScrollArea area(menu);
        area.show();
        const int before = area.sizeHint().width();

        // A section added later, e.g. a sensor section, does not change the width of the menu.
        auto* wrapped = new QLabel(QStringLiteral("A long text that wraps. ").repeated(10), menu);
        wrapped->setWordWrap(true);
        layout->addWidget(wrapped);
        QTest::qWait(10);
        QCOMPARE(area.sizeHint().width(), before);
        QCOMPARE(area.minimumWidth(), before);
    }

    // A fixed text wider than the sidebar width, e.g. with a wide font, widens the menu instead of being cut off.
    static void IsAsWideAsItsWidestFixedText() {
        auto* menu = new QWidget();
        auto* layout = new QVBoxLayout(menu);
        auto* box = new QCheckBox(QString(30, QLatin1Char('W')).repeated(3), menu);
        layout->addWidget(box);

        const MenuScrollArea area(menu);

        QVERIFY(menu->minimumSizeHint().width() > sidebar_form::SidebarWidth(area));
        QCOMPARE(area.minimumWidth(), menu->minimumSizeHint().width() + Extra(area));
        QCOMPARE(area.sizeHint().width(), area.minimumWidth());
    }

    // A section with a wider fixed text added later widens the menu; hiding it again does not narrow it.
    static void GrowsForAWiderSectionAndDoesNotShrink() {
        auto* menu = new QWidget();
        auto* layout = new QVBoxLayout(menu);
        layout->addWidget(new QLabel(QStringLiteral("Short"), menu));
        MenuScrollArea area(menu);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        const int before = area.minimumWidth();

        auto* box = new QCheckBox(QString(30, QLatin1Char('W')).repeated(3), menu);
        layout->addWidget(box);
        QTRY_VERIFY(area.minimumWidth() > before);
        const int widened = area.minimumWidth();
        QTRY_VERIFY(box->width() >= box->sizeHint().width());

        box->hide();
        QTest::qWait(10);
        QCOMPARE(area.minimumWidth(), widened);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::MenuScrollAreaTest)
#include "menu_scroll_area_test.moc"
