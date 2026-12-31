// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Keyboard use of the orchestration editor: Tab cycling through the nodes with the
// focus ring, moving nodes with the arrow keys as one undo step per key sequence, Escape, the zoom and recording
// shortcuts, and their scope: no editor shortcut acts on the Visualization tab or takes keys from a text field. Also the
// shortcut overview of the Help menu and the absence of clashing shortcuts. Uses Vecosim's test FMUs TestSource
// (SensorView out) and TestSensor (SensorView in, SensorData out).

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QTabWidget>
#include <QTest>
#include <QTreeWidget>

#include "editor/system_edits.h"
#include "gui/canvas_items.h"
#include "gui/design_tokens.h"
#include "gui/main_window.h"
#include "gui/orchestration_tab.h"
#include "gui/properties_panel.h"
#include "gui/shortcuts_dialog.h"
#include "gui/system_canvas_view.h"
#include "gui/system_scene.h"
#include "gui/validated_line_edit.h"
#include "support/collecting_reporter.h"
#include "support/key_input.h"

namespace vecosim::gui {

namespace {

QString TestFmu(const std::string& name) { return QString::fromStdString((std::filesystem::u8path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu")).u8string()); }

std::shared_ptr<report::Reporter> Reporter(const std::shared_ptr<test::CollectingSink>& sink) {
    auto reporter = std::make_shared<report::Reporter>();
    reporter->AddSink(sink);
    return reporter;
}

// Gives a widget the keyboard focus in its active window.
bool Focus(QWidget* widget) {
    widget->activateWindow();
    widget->setFocus(Qt::OtherFocusReason);
    return QTest::qWaitFor([widget] { return QApplication::focusWidget() == widget; });
}

// Sends a held arrow key's repeated press straight to a widget, as the keyboard does while the key is held.
void RepeatKey(QWidget* widget, const Qt::Key key) {
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(), true);
    QApplication::sendEvent(widget, &press);
}

// Top-left corner of a node on the canvas.
QPointF Position(const OrchestrationTab& tab, const std::string& name) { return tab.Scene()->Node(name)->pos(); }

}  // namespace

class EditorKeyboardTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        sink_ = std::make_shared<test::CollectingSink>();
        tab_ = std::make_unique<OrchestrationTab>(Reporter(sink_));
        tab_->resize(1200, 700);
        // The menus of the main window, for the shortcuts.
        tab_->addActions({tab_->UndoAction(), tab_->RedoAction(), tab_->DeleteAction(), tab_->SelectAllAction(), tab_->RecordOutputAction(), tab_->RecordAllAction()});
        tab_->show();
        QVERIFY(QTest::qWaitForWindowActive(tab_.get()));
        QVERIFY(tab_->NewSystem());
        tab_->View()->SetZoom(1.0);
        tab_->View()->centerOn(QPointF(300.0, 100.0));
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        tab_.reset();
    }

    void TabCyclesThroughTheNodesFromLeftToRight() {
        // Added out of order: the cycle follows the positions, not the order of the components.
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(800, 0)));
        tab_->Scene()->clearSelection();
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_Tab);
        QCOMPARE(Selected(), std::string("TestSource"));
        QVERIFY(tab_->Scene()->Node("TestSource")->hasFocus());  // drawn with the focus ring
        Key(Qt::Key_Tab);
        QCOMPARE(Selected(), std::string("TestSensor"));
        Key(Qt::Key_Tab);
        QCOMPARE(Selected(), std::string("Visualizer"));
        Key(Qt::Key_Tab);  // wraps around
        QCOMPARE(Selected(), std::string("TestSource"));
        Key(Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(Selected(), std::string("Visualizer"));
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(tab_->View()));
        // The properties follow the selection.
        QCOMPARE(tab_->Properties()->Field(QStringLiteral("component_name"))->text(), QStringLiteral("Visualizer"));
    }

    void TheFocusRingFollowsAClickAndSurvivesAnEdit() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(Focus(tab_->View()));
        // A click on the header of TestSensor gives it the focus; Shift+Tab then goes back to TestSource.
        const NodeItem* sensor = tab_->Scene()->Node("TestSensor");
        QTest::mouseClick(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, tab_->View()->mapFromScene(sensor->mapToScene(QPointF(sensor->Size().width() / 2.0, 6.0))));
        QVERIFY(tab_->Scene()->Node("TestSensor")->hasFocus());
        QCOMPARE(Selected(), std::string("TestSensor"));
        Key(Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(Selected(), std::string("TestSource"));

        Key(Qt::Key_Right);  // an edit rebuilds the scene

        QVERIFY(tab_->Scene()->Node("TestSource")->hasFocus());
        Key(Qt::Key_Tab);
        QCOMPARE(Selected(), std::string("TestSensor"));
    }

    void AnEmptyCanvasLetsTheFocusMoveOn() {
        QVERIFY(Focus(tab_->View()));
        Key(Qt::Key_Tab);  // no nodes: the usual focus chain
        QVERIFY(QApplication::focusWidget() != static_cast<QWidget*>(tab_->View()));
    }

    void TheFocusRingIsPaintedOutsideTheHitArea() {
        // The ring lies within the bounding rectangle, but clicks and the rubber band use the node as before.
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        const NodeItem* node = tab_->Scene()->Node("TestSource");
        const qreal outer = design_tokens::kFocusRingOffset + design_tokens::kFocusRingWidth / 2.0;
        const QRectF ring = QRectF(QPointF(0.0, 0.0), node->Size()).adjusted(-outer, -outer, outer, outer);
        QVERIFY(node->boundingRect().contains(ring));
        QVERIFY(!node->shape().contains(QPointF(node->Size().width() / 2.0, -outer + 0.25)));  // above the node, on the ring
        QVERIFY(node->shape().contains(QPointF(node->Size().width() / 2.0, 1.0)));
    }

    void ArrowKeysMoveTheSelectedNodesAsOneUndoStep() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        tab_->Scene()->SelectComponent("TestSource");
        const QPointF start = Position(*tab_, "TestSource");
        const QPointF other = Position(*tab_, "TestSensor");
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_Right);
        RepeatKey(tab_->View(), Qt::Key_Right);  // held
        Key(Qt::Key_Right);
        Key(Qt::Key_Down, Qt::ShiftModifier);

        const double step = SystemCanvasView::kKeyboardStep;
        const double large = SystemCanvasView::kLargeKeyboardStep;
        QCOMPARE(Position(*tab_, "TestSource"), start + QPointF(3.0 * step, large));
        QCOMPARE(Position(*tab_, "TestSensor"), other);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Move TestSource"));
        QVERIFY(tab_->IsModified());

        Key(Qt::Key_Z, Qt::ControlModifier);  // one step for the whole sequence
        QCOMPARE(Position(*tab_, "TestSource"), start);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Add FMU"));
    }

    void AnotherKeyOrTheFocusEndsTheKeySequence() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        tab_->Scene()->SelectComponent("TestSource");
        const QPointF start = Position(*tab_, "TestSource");
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_Right);
        Key(Qt::Key_X);  // ends the sequence
        Key(Qt::Key_Right);
        QVERIFY(Focus(tab_->Properties()->Field(QStringLiteral("component_name"))));
        QVERIFY(Focus(tab_->View()));
        Key(Qt::Key_Right);

        QCOMPARE(Position(*tab_, "TestSource"), start + QPointF(3.0 * SystemCanvasView::kKeyboardStep, 0.0));
        QVERIFY(tab_->Undo());
        QVERIFY(tab_->Undo());
        QCOMPARE(Position(*tab_, "TestSource"), start + QPointF(SystemCanvasView::kKeyboardStep, 0.0));
        QVERIFY(tab_->Undo());
        QCOMPARE(Position(*tab_, "TestSource"), start);
    }

    void TabEndsTheKeySequence() {
        // Moves of a node, Tab away and back, and moves again are two undo steps.
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        tab_->Scene()->SelectComponent("TestSource");
        const QPointF start = Position(*tab_, "TestSource");
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_Right);
        Key(Qt::Key_Tab);
        Key(Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(Selected(), std::string("TestSource"));
        Key(Qt::Key_Right);

        QVERIFY(tab_->Undo());
        QCOMPARE(Position(*tab_, "TestSource"), start + QPointF(SystemCanvasView::kKeyboardStep, 0.0));
    }

    void ArrowKeysWithoutSelectionOrInATextFieldMoveNothing() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        const QPointF start = Position(*tab_, "TestSource");
        tab_->Scene()->clearSelection();
        QVERIFY(Focus(tab_->View()));
        Key(Qt::Key_Right);
        QCOMPARE(Position(*tab_, "TestSource"), start);

        // The name field of the selected node keeps its keys.
        tab_->Scene()->SelectComponent("TestSource");
        QLineEdit* name = tab_->Properties()->Field(QStringLiteral("component_name"));
        QVERIFY(Focus(name));
        name->setCursorPosition(0);
        Key(Qt::Key_Right);
        QCOMPARE(name->cursorPosition(), 1);
        Key(Qt::Key_Tab);  // the usual focus chain, no node cycling
        QVERIFY(QApplication::focusWidget() != name);
        QCOMPARE(Selected(), std::string("TestSource"));
        QCOMPARE(Position(*tab_, "TestSource"), start);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Add FMU"));
    }

    void ArrowKeysMoveNothingWhileLocked() {
        // Nothing moves while a run is active.
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        tab_->Scene()->SelectComponent("TestSource");
        const QPointF start = Position(*tab_, "TestSource");
        tab_->SetLocked(true);
        QVERIFY(Focus(tab_->View()));
        Key(Qt::Key_Right);
        QCOMPARE(Position(*tab_, "TestSource"), start);
        QVERIFY(!tab_->RecordOutputAction()->isEnabled());
        tab_->SetLocked(false);
    }

    void EscapeClearsTheSelection() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        tab_->Scene()->SelectComponent("TestSource");
        QVERIFY(Focus(tab_->View()));
        Key(Qt::Key_Escape);
        QVERIFY(tab_->Scene()->selectedItems().isEmpty());
    }

    void ZoomShortcutsWorkInTheTab() {
        QVERIFY(Focus(tab_->Properties()->Field(QStringLiteral("system_name"))));  // anywhere in the tab, e.g. the system's name
        Key(Qt::Key_Plus, Qt::ControlModifier);
        QVERIFY(tab_->View()->Zoom() > 1.0);
        Key(Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(tab_->View()->Zoom(), 1.0);
        Key(Qt::Key_Minus, Qt::ControlModifier);
        QVERIFY(tab_->View()->Zoom() < 1.0);
    }

    void CtrlRRecordsTheSelectedOutput() {
        // The output of a selected connection, or the only output of a selected node.
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        tab_->Scene()->SelectConnection(0);
        QVERIFY(tab_->RecordOutputAction()->isEnabled());
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_R, Qt::ControlModifier);

        QCOMPARE(tab_->Document()->connections.size(), std::size_t {2});
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[1].from.port), QStringLiteral("OSMPSensorViewOut"));
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Record OSMPSensorViewOut"));

        tab_->Scene()->SelectComponent("TestSensor");
        Key(Qt::Key_R, Qt::ControlModifier);
        QCOMPARE(tab_->Document()->connections.size(), std::size_t {3});
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[2].from.port), QStringLiteral("OSMPSensorDataOut"));

        // A node without outputs names none.
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(800, 0)));
        tab_->Scene()->SelectComponent("Visualizer");
        QVERIFY(!tab_->RecordOutputAction()->isEnabled());
        QVERIFY(!tab_->RecordSelectedOutput());
        QVERIFY(tab_->LastMessage().contains(QStringLiteral("Select a connection")));
    }

    void CtrlShiftRRecordsAllVisualizedStreams() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(400, 0)));
        QVERIFY(!tab_->RecordAllAction()->isEnabled());  // a visualizer without inputs
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"Visualizer", "OSMPIn[1]"}));
        QVERIFY(tab_->RecordAllAction()->isEnabled());
        QVERIFY(Focus(tab_->View()));

        Key(Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);

        const auto writers = std::count_if(tab_->Document()->components.begin(), tab_->Document()->components.end(),
                                           [](const ssp::SsdComponent& component) { return component.kind == cosim::NodeKind::kTraceWriter; });
        QCOMPARE(writers, 1);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Record All Visualized Streams"));
    }

    void EditorShortcutsDoNothingInTheOtherTab() {
        // As in the main window, whose Edit menu holds the editing actions as window shortcuts and whose Orchestration tab
        // holds the recording actions itself: a tab widget with the Orchestration tab and a second tab in place of the
        // Visualization tab (whose 3D view needs OpenGL).
        QTabWidget tabs;
        auto* other = new QWidget(&tabs);  // owned by the tab widget

        // The tab stays owned by tab_: it leaves the tab widget before that is deleted, also when a check fails.
        struct Release {
            QWidget* tab;
            Release(const Release&) = delete;
            Release(Release&&) = delete;
            Release& operator=(const Release&) = delete;
            Release& operator=(Release&&) = delete;

            ~Release() { tab->setParent(nullptr); }
        } const release {tab_.get()};

        tab_->setParent(&tabs);
        tabs.addTab(tab_.get(), QStringLiteral("Orchestration"));
        tabs.addTab(other, QStringLiteral("Visualization"));
        tabs.addActions({tab_->UndoAction(), tab_->RedoAction(), tab_->DeleteAction(), tab_->RenameAction(), tab_->SelectAllAction()});
        tabs.resize(1200, 800);
        tabs.show();
        QVERIFY(QTest::qWaitForWindowActive(&tabs));
        tab_->SetTextAsker([](const QString& /*title*/, const QString& /*label*/, const QString& /*text*/) { return std::optional<QString>(QStringLiteral("Renamed")); });
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(400, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"Visualizer", "OSMPIn[1]"}));
        tab_->Scene()->SelectComponent("TestSource");
        const ssp::SsdDocument before = *tab_->Document();
        const double zoom = tab_->View()->Zoom();

        tabs.setCurrentWidget(other);
        QVERIFY(Focus(other));
        for (const QKeySequence& keys :
             {QKeySequence(QKeySequence::Undo), QKeySequence(QKeySequence::Delete), QKeySequence(QKeySequence::SelectAll), QKeySequence(Qt::CTRL | Qt::Key_R),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::Key_F2)}) {
            const QKeyCombination combination = keys[0];
            test::PressKey(&tabs, combination.key(), combination.keyboardModifiers());
        }

        QVERIFY(*tab_->Document() == before);
        QCOMPARE(tab_->View()->Zoom(), zoom);
        // Ctrl+Tab on the canvas switches the tabs (no keyboard trap); back in the Orchestration tab, the keys edit.
        tabs.setCurrentWidget(tab_.get());
        QVERIFY(Focus(tab_->View()));
        test::PressKey(&tabs, Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(tabs.currentWidget(), other);
        tabs.setCurrentWidget(tab_.get());
        QVERIFY(Focus(tab_->View()));
        test::PressKey(&tabs, Qt::Key_R, Qt::ControlModifier);
        QCOMPARE(tab_->Document()->components.size(), std::size_t {3});
    }

    static void TheOverviewListsEveryShortcut() {
        // Help > Keyboard Shortcuts lists every shortcut of the window's actions, in menus or not, with its action,
        // and the canvas and 3D keys.
        MainWindow window(std::make_shared<report::Reporter>());
        auto* help = window.findChild<QAction*>(QStringLiteral("show_shortcuts"));
        QVERIFY(help != nullptr);
        help->trigger();
        ShortcutsDialog* dialog = window.GetShortcutsDialog();
        QVERIFY(dialog != nullptr);
        QVERIFY(dialog->isVisible());

        std::map<QString, QString> listed;  // keys -> description
        std::vector<QString> groups;
        QTreeWidget* list = dialog->List();
        for (int group = 0; group < list->topLevelItemCount(); ++group) {
            groups.push_back(list->topLevelItem(group)->text(0));
            for (int entry = 0; entry < list->topLevelItem(group)->childCount(); ++entry) {
                listed[list->topLevelItem(group)->child(entry)->text(1)] = list->topLevelItem(group)->child(entry)->text(0);
            }
        }
        for (const QAction* action : window.findChildren<QAction*>()) {
            if (action->shortcuts().isEmpty() || action->associatedObjects().isEmpty()) {
                continue;
            }
            QStringList keys;
            for (const QKeySequence& shortcut : action->shortcuts()) {
                keys << shortcut.toString(QKeySequence::NativeText);
            }
            QVERIFY2(listed.count(keys.join(QStringLiteral(", "))) == 1, qPrintable(action->text()));
        }
        QCOMPARE(listed.at(QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText)), QStringLiteral("Undo"));
        QCOMPARE(listed.at(QStringLiteral("Ctrl+R")), QStringLiteral("Record Selected Output"));
        QCOMPARE(listed.at(QStringLiteral("Ctrl+Shift+R")), QStringLiteral("Record All Visualized Streams"));
        QCOMPARE(listed.at(QStringLiteral("Tab, Shift+Tab")), QStringLiteral("Select the next or previous node"));
        QCOMPARE(listed.at(QStringLiteral("W, S")), QStringLiteral("Move the camera forward or backward"));
        QCOMPARE(listed.at(QStringLiteral("Space")), QStringLiteral("Play/Pause"));
        QCOMPARE(listed.at(QStringLiteral("Left")), QStringLiteral("Previous Frame"));
        QCOMPARE(listed.at(QStringLiteral("Right")), QStringLiteral("Next Frame"));
        QCOMPARE(listed.at(QStringLiteral("Shift+Space")), QStringLiteral("Stop"));
        QCOMPARE(listed.at(QStringLiteral("F5")), QStringLiteral("Run"));
        QCOMPARE(listed.at(QStringLiteral("Shift+F5")), QStringLiteral("Stop"));
        for (const QString& group : {QStringLiteral("File"), QStringLiteral("Edit (Orchestration tab)"), QStringLiteral("Playback (3D view and playback bar)"),
                                     QStringLiteral("Simulation"), QStringLiteral("Recording (Orchestration tab)"), QStringLiteral("Help")}) {
            QVERIFY2(std::find(groups.begin(), groups.end(), group) != groups.end(), qPrintable(group));
        }
        QCOMPARE(listed.at(QKeySequence(QKeySequence::HelpContents).toString(QKeySequence::NativeText)), QStringLiteral("User Manual"));

        // Opened again, it is built anew and stays one dialog.
        window.ShowShortcuts();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(window.findChildren<ShortcutsDialog*>().size(), 1);
    }

    static void NoTwoActionsShareAShortcut() {
        // Clashes: every key sequence belongs to one action of the window.
        const MainWindow window(std::make_shared<report::Reporter>());
        std::map<QKeySequence, QString> owners;
        QStringList clashes;
        for (const QAction* action : window.findChildren<QAction*>()) {
            for (const QKeySequence& shortcut : action->shortcuts()) {
                const auto [found, inserted] = owners.emplace(shortcut, action->text());
                if (!inserted) {
                    clashes << QStringLiteral("%1: %2 and %3").arg(shortcut.toString(), found->second, action->text());
                }
            }
        }
        QVERIFY2(clashes.isEmpty(), qPrintable(clashes.join(QStringLiteral("; "))));
        // The canvas and 3D view keys are no action shortcuts.
        for (const QKeySequence& key :
             {QKeySequence(Qt::Key_Tab), QKeySequence(Qt::Key_Up), QKeySequence(Qt::Key_Down), QKeySequence(Qt::Key_F), QKeySequence(Qt::Key_Escape), QKeySequence(Qt::Key_W),
              QKeySequence(Qt::Key_A), QKeySequence(Qt::Key_S), QKeySequence(Qt::Key_D), QKeySequence(Qt::Key_E), QKeySequence(Qt::Key_Q)}) {
            QVERIFY2(owners.count(key) == 0, qPrintable(key.toString()));
        }
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    void Key(const Qt::Key key, const Qt::KeyboardModifiers modifiers = Qt::NoModifier) { test::PressKey(tab_.get(), key, modifiers); }

    [[nodiscard]] std::string Selected() const { return tab_->Scene()->SelectedComponent().value_or(std::string()); }

    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<OrchestrationTab> tab_;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::EditorKeyboardTest)
#include "editor_keyboard_test.moc"
