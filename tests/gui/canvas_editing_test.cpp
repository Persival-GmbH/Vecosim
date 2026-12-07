// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Editing on the orchestration canvas with simulated mouse events on the viewport: connecting by
// dragging, refused and replacing connections, moving and undo, deleting, renaming, the ground-truth source, adding
// nodes by dropping `.fmu` files and library entries, and the lock while a run is active. Uses Vecosim's test FMUs
// TestSource (SensorView out) and TestSensor (SensorView in, SensorData out).

#include <filesystem>
#include <memory>
#include <string>

#include <QAction>
#include <QApplication>
#include <QDropEvent>
#include <QMimeData>
#include <QTest>
#include <QTreeWidget>
#include <QUrl>

#include "editor/system_layout.h"
#include "gui/canvas_items.h"
#include "gui/library_panel.h"
#include "gui/orchestration_tab.h"
#include "gui/system_canvas_view.h"
#include "gui/system_scene.h"
#include "support/collecting_reporter.h"

namespace vecosim::gui {

namespace {

// With "/" on every platform, as the library lists its FMUs.
QString TestFmu(const std::string& name) { return QString::fromStdString((std::filesystem::u8path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu")).generic_u8string()); }

std::shared_ptr<report::Reporter> Reporter(const std::shared_ptr<test::CollectingSink>& sink) {
    auto reporter = std::make_shared<report::Reporter>();
    reporter->AddSink(sink);
    return reporter;
}

// Sends a drop of mime data to the canvas at a scene point, as a drag from the file manager or the library would.
void Drop(SystemCanvasView& view, QMimeData& mime_data, const QPointF& scene_point) {
    const QPoint point = view.mapFromScene(scene_point);
    QDragEnterEvent enter(point, Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &enter);
    QDropEvent drop(QPointF(point), Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &drop);
}

}  // namespace

class CanvasEditingTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        sink_ = std::make_shared<test::CollectingSink>();
        tab_ = std::make_unique<OrchestrationTab>(Reporter(sink_));
        tab_->resize(1200, 700);
        tab_->show();
        QVERIFY(QTest::qWaitForWindowExposed(tab_.get()));
        QVERIFY(tab_->NewSystem());
        // A fixed view: 100% with the scene origin in the middle.
        tab_->View()->SetZoom(1.0);
        tab_->View()->centerOn(QPointF(300.0, 100.0));
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        tab_.reset();
    }

    void DraggingAnOutputToAnInputConnectsThem() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QCOMPARE(tab_->Scene()->Node("TestSensor")->PortItems().size(), std::size_t {2});

        Drag(Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"), Anchor("TestSensor", ssp::PortDirection::kInput, "OSMPSensorViewIn"));

        QCOMPARE(tab_->Document()->connections.size(), std::size_t {1});
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].from.node), QStringLiteral("TestSource"));
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].to.port), QStringLiteral("OSMPSensorViewIn"));
        QCOMPARE(tab_->Scene()->Connections().size(), std::size_t {1});
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Connect"));
        QVERIFY(tab_->IsModified());
    }

    void AConnectionCanAlsoBeDraggedFromTheInput() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));

        Drag(Anchor("TestSensor", ssp::PortDirection::kInput, "OSMPSensorViewIn"), Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"));

        QCOMPARE(tab_->Document()->connections.size(), std::size_t {1});
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].from.node), QStringLiteral("TestSource"));
    }

    void AnIncompatibleDropDoesNothingAndShowsTheReason() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(300, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(600, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        const QPoint from = Anchor("TestSensor", ssp::PortDirection::kOutput, "OSMPSensorDataOut");
        const QPoint to = Anchor("TestSensor_2", ssp::PortDirection::kInput, "OSMPSensorViewIn");

        // While dragging: the SensorView input is dimmed, the hovered reason is in the status bar.
        QTest::mousePress(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(tab_->View()->viewport(), to);
        QVERIFY(tab_->Scene()->IsConnecting());
        QCOMPARE(tab_->Scene()->Node("TestSensor_2")->FindPortItem(ssp::PortDirection::kInput, "OSMPSensorViewIn")->Highlight(), DropHighlight::kIncompatible);
        QVERIFY(tab_->LastMessage().contains(QStringLiteral("SensorData cannot feed a SensorView input")));
        QTest::mouseRelease(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, to);

        QVERIFY(!tab_->Scene()->IsConnecting());
        QCOMPARE(tab_->Document()->connections.size(), std::size_t {1});
        QVERIFY(tab_->LastMessage().contains(QStringLiteral("SensorData cannot feed a SensorView input")));
        QCOMPARE(tab_->Scene()->Node("TestSensor_2")->FindPortItem(ssp::PortDirection::kInput, "OSMPSensorViewIn")->Highlight(), DropHighlight::kNone);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Connect"));  // the earlier connection, nothing new
    }

    void CompatiblePortsAreHighlightedWhileDragging() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(400, 300)));

        QTest::mousePress(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"));

        QCOMPARE(tab_->Scene()->Node("TestSensor")->FindPortItem(ssp::PortDirection::kInput, "OSMPSensorViewIn")->Highlight(), DropHighlight::kCompatible);
        QCOMPARE(tab_->Scene()->Node("Visualizer")->Highlight(), DropHighlight::kCompatible);
        QTest::mouseRelease(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"));
        QCOMPARE(tab_->Scene()->Node("Visualizer")->Highlight(), DropHighlight::kNone);
        QVERIFY(tab_->Document()->connections.empty());
    }

    void ADropOntoAnOccupiedInputReplacesItsConnection() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 200)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 100)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));

        Drag(Anchor("TestSource_2", ssp::PortDirection::kOutput, "OSMPSensorViewOut"), Anchor("TestSensor", ssp::PortDirection::kInput, "OSMPSensorViewIn"));

        QCOMPARE(tab_->Document()->connections.size(), std::size_t {1});  // One connection per input
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].from.node), QStringLiteral("TestSource_2"));
        // One undo step brings the old connection back.
        QVERIFY(tab_->Undo());
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].from.node), QStringLiteral("TestSource"));
    }

    void ADropOnTheVisualizerAddsItsFreeInput() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(400, 0)));
        const NodeItem* visualizer = tab_->Scene()->Node("Visualizer");

        Drag(Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"), tab_->View()->mapFromScene(visualizer->sceneBoundingRect().center()));

        QCOMPARE(tab_->Document()->connections.size(), std::size_t {1});
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].to.port), QStringLiteral("OSMPIn[1]"));
        QCOMPARE(tab_->Scene()->Node("Visualizer")->PortItems().size(), std::size_t {1});
    }

    void DraggingANodeMovesItAsOneUndoStep() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        const QPointF start = tab_->Scene()->Node("TestSensor")->pos();
        const std::optional<ssp::SsdGeometry> geometry = tab_->Document()->components[1].geometry;
        // The header, away from the port handles.
        const QPoint grip = tab_->View()->mapFromScene(start + QPointF(60.0, 10.0));

        QTest::mousePress(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, grip);
        QTest::mouseMove(tab_->View()->viewport(), grip + QPoint(50, 30));
        QTest::mouseMove(tab_->View()->viewport(), grip + QPoint(100, 60));
        QTest::mouseRelease(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, grip + QPoint(100, 60));

        QCOMPARE(tab_->Scene()->Node("TestSensor")->pos(), start + QPointF(100.0, 60.0));
        QVERIFY(!(tab_->Document()->components[1].geometry == geometry));
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Move TestSensor"));
        // The connection follows the node.
        QCOMPARE(tab_->Scene()->Connections().front()->path().elementAt(tab_->Scene()->Connections().front()->path().elementCount() - 1).x,
                 tab_->Scene()->Node("TestSensor")->pos().x());

        QVERIFY(tab_->Undo());

        QCOMPARE(tab_->Scene()->Node("TestSensor")->pos(), start);
        QVERIFY(tab_->Document()->components[1].geometry == geometry);
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Connect"));
        QVERIFY(tab_->Redo());
        QCOMPARE(tab_->Scene()->Node("TestSensor")->pos(), start + QPointF(100.0, 60.0));
    }

    void DeleteRemovesTheNodeAndItsConnections() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(800, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        QVERIFY(tab_->ConnectPorts({"TestSensor", "OSMPSensorDataOut"}, {"Visualizer", "OSMPIn[1]"}));
        QTest::mouseClick(tab_->View()->viewport(), Qt::LeftButton, Qt::NoModifier, tab_->View()->mapFromScene(tab_->Scene()->Node("TestSensor")->pos() + QPointF(60, 10)));
        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("TestSensor"));
        QVERIFY(tab_->DeleteAction()->isEnabled());

        QCOMPARE(tab_->DeleteAction()->shortcut(), QKeySequence(QKeySequence::Delete));

        tab_->DeleteAction()->trigger();

        QCOMPARE(tab_->Document()->components.size(), std::size_t {2});
        QVERIFY(tab_->Document()->connections.empty());
        QVERIFY(tab_->Scene()->Node("TestSensor") == nullptr);
        QVERIFY(tab_->Scene()->Connections().empty());
        // The visualizer's input went with its connection.
        QVERIFY(tab_->Scene()->Node("Visualizer")->PortItems().empty());
    }

    void SelectAllAndDeleteEmptiesTheSystem() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));

        tab_->SelectAllAction()->trigger();
        QVERIFY(tab_->DeleteSelection());

        QVERIFY(tab_->Document()->components.empty());
        QVERIFY(tab_->Undo());
        QCOMPARE(tab_->Document()->components.size(), std::size_t {2});
    }

    void RenamingKeepsTheConnections() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        tab_->SetTextAsker([](const QString& /*title*/, const QString& /*label*/, const QString& text) {
            return text == QStringLiteral("TestSensor") ? std::optional<QString>(QStringLiteral("lidar")) : std::nullopt;
        });
        tab_->Scene()->SelectComponent("TestSensor");

        tab_->RenameAction()->trigger();

        QVERIFY(tab_->Scene()->Node("lidar") != nullptr);
        QCOMPARE(QString::fromStdString(tab_->Document()->connections[0].to.node), QStringLiteral("lidar"));
        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("lidar"));
        // A name in use is refused with the reason in the status bar.
        QVERIFY(!tab_->RenameComponent("lidar", "TestSource"));
        QVERIFY(!tab_->LastMessage().isEmpty());
        QVERIFY(tab_->Scene()->Node("lidar") != nullptr);
    }

    void UseAsGroundTruthSourceMarksTheInput() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(300, 0)));
        QVERIFY(tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(700, 0)));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        QVERIFY(tab_->ConnectPorts({"TestSensor", "OSMPSensorDataOut"}, {"Visualizer", "OSMPIn[1]"}));
        QVERIFY(tab_->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"Visualizer", "OSMPIn[2]"}));
        // The default: the first SensorView input.
        QVERIFY(tab_->Scene()->Node("Visualizer")->FindPortItem(ssp::PortDirection::kInput, "OSMPIn[2]")->Port().ground_truth);

        QVERIFY(tab_->UseAsGroundTruth("Visualizer", "OSMPIn[1]"));

        QVERIFY(tab_->Scene()->Node("Visualizer")->FindPortItem(ssp::PortDirection::kInput, "OSMPIn[1]")->Port().ground_truth);
        QCOMPARE(tab_->Document()->components[2].ground_truth_input, std::optional<std::string>("OSMPIn[1]"));
    }

    void DroppingAnFmuFileAddsANodeWithTheInterfacesPorts() {
        // A .fmu dragged from the file manager.
        QMimeData mime_data;
        mime_data.setUrls({QUrl::fromLocalFile(TestFmu("TestSensor"))});

        Drop(*tab_->View(), mime_data, QPointF(120, 80));

        QCOMPARE(tab_->Document()->components.size(), std::size_t {1});
        const NodeItem* node = tab_->Scene()->Node("TestSensor");
        QVERIFY(node != nullptr);
        QCOMPARE(node->PortItems().size(), std::size_t {2});
        QCOMPARE(QString::fromStdString(node->PortItems()[0]->Port().message_type), QStringLiteral("SensorView"));
        QVERIFY(std::abs(node->pos().x() - 120.0) < 1.0);
        QVERIFY(tab_->RecentFmus().contains(TestFmu("TestSensor")));
        QCOMPARE(tab_->UndoAction()->text(), QStringLiteral("&Undo Add FMU"));
    }

    void OtherFilesAreNotDroppedOnTheCanvas() {
        QMimeData mime_data;
        mime_data.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/system.ssd"))});

        Drop(*tab_->View(), mime_data, QPointF(0, 0));

        QVERIFY(tab_->Document()->components.empty());
    }

    void LibraryEntriesAreAddedByDropAndDoubleClick() {
        QMimeData mime_data;
        mime_data.setData(LibraryPanel::kMimeType, LibraryPanel::EntryForKind(cosim::NodeKind::kVisualizer).toUtf8());
        Drop(*tab_->View(), mime_data, QPointF(0, 0));
        QVERIFY(tab_->Scene()->Node("Visualizer") != nullptr);

        // Built-in > Trace Writer.
        QTreeWidget* tree = tab_->Library()->Tree();
        QTreeWidgetItem* writer = tree->topLevelItem(0)->child(1);
        QCOMPARE(writer->text(0), QStringLiteral("Trace Writer"));
        emit tree->itemDoubleClicked(writer, 0);

        QVERIFY(tab_->Scene()->Node("TraceWriter") != nullptr);
        // A second visualizer is refused with the reason.
        QVERIFY(!tab_->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));
        QVERIFY(tab_->LastMessage().contains(QStringLiteral("already has a visualizer")));
    }

    void NothingCanBeEditedWhileLocked() {
        QVERIFY(tab_->AddFmu(TestFmu("TestSource"), QPointF(0, 0)));
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(400, 0)));
        const QPointF start = tab_->Scene()->Node("TestSensor")->pos();
        tab_->SetLocked(true);

        Drag(Anchor("TestSource", ssp::PortDirection::kOutput, "OSMPSensorViewOut"), Anchor("TestSensor", ssp::PortDirection::kInput, "OSMPSensorViewIn"));
        const QPoint grip = tab_->View()->mapFromScene(start + QPointF(60.0, 10.0));
        Drag(grip, grip + QPoint(80, 0));
        QMimeData mime_data;
        mime_data.setUrls({QUrl::fromLocalFile(TestFmu("TestSensor"))});
        Drop(*tab_->View(), mime_data, QPointF(0, 300));

        QVERIFY(tab_->Document()->connections.empty());
        QCOMPARE(tab_->Scene()->Node("TestSensor")->pos(), start);
        QCOMPARE(tab_->Document()->components.size(), std::size_t {2});
        QVERIFY(!tab_->UndoAction()->isEnabled());
        QVERIFY(!tab_->Undo());

        tab_->SetLocked(false);
        QVERIFY(tab_->UndoAction()->isEnabled());
    }

    void AFontChangeMeasuresTheNodesAgain() {
        // Regression: a font change repainted the nodes without measuring them again.
        QVERIFY(tab_->AddFmu(TestFmu("TestSensor"), QPointF(0, 0)));
        const QSizeF before = tab_->Scene()->Node("TestSensor")->Size();
        QFont font = tab_->View()->font();
        font.setPointSizeF(font.pointSizeF() * 2.0);

        tab_->View()->setFont(font);

        QVERIFY(tab_->Scene()->Node("TestSensor")->Size().height() > before.height());
    }

    void AnFmuThatCannotBeReadIsAddedWithItsError() {
        QVERIFY(tab_->AddFmu(QStringLiteral("/nonexistent/folder/Missing.fmu"), QPointF(0, 0)));

        QCOMPARE(tab_->Document()->components.size(), std::size_t {1});
        QCOMPARE(QString::fromStdString(tab_->Document()->components[0].name), QStringLiteral("Missing"));
        QVERIFY(tab_->Scene()->Node("Missing")->Content().severity == report::Severity::kError);
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    // The view point of a port handle.
    [[nodiscard]] QPoint Anchor(const std::string& node, const ssp::PortDirection direction, const std::string& port) const {
        const NodeItem* item = tab_->Scene()->Node(node);
        if (item == nullptr) {
            return {};
        }
        return tab_->View()->mapFromScene(*item->PortAnchor(direction, port));
    }

    // A left-button drag on the canvas.
    void Drag(const QPoint& from, const QPoint& to) const {
        QWidget* viewport = tab_->View()->viewport();
        QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(viewport, (from + to) / 2);
        QTest::mouseMove(viewport, to);
        QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, to);
    }

    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<OrchestrationTab> tab_;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::CanvasEditingTest)
#include "canvas_editing_test.moc"
