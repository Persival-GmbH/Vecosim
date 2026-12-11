// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The Orchestration tab with its read-only canvas, properties, library and problems: a synthetic
// three-node system (source -> sensor -> visualizer, easySSP-style geometry) with Vecosim's test FMUs, the example
// system dummy_sensor, and every SSD of the test data.

#include "gui/orchestration_tab.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include <QAction>
#include <QApplication>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QTreeWidget>

#include "editor/system_layout.h"
#include "gui/canvas_items.h"
#include "gui/library_panel.h"
#include "gui/problems_dialog.h"
#include "gui/properties_panel.h"
#include "gui/system_canvas_view.h"
#include "gui/system_scene.h"
#include "platform/bundled_fmus.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::gui {

namespace {

constexpr int kInterfaceTimeoutMilliseconds = 20000;

std::filesystem::path SourceDirectory() { return std::filesystem::u8path(VECOSIM_SOURCE_DIR); }

std::filesystem::path TestFmu(const std::string& name) { return std::filesystem::u8path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu"); }

QString Path(const std::filesystem::path& path) { return QString::fromStdString(path.u8string()); }

std::shared_ptr<report::Reporter> Reporter(const std::shared_ptr<test::CollectingSink>& sink) {
    auto reporter = std::make_shared<report::Reporter>();
    reporter->AddSink(sink);
    return reporter;
}

// The row of a table whose first column starts with a text; nullptr if there is none.
QTreeWidgetItem* Row(const QTreeWidget& table, const QString& name) {
    for (int index = 0; index < table.topLevelItemCount(); ++index) {
        if (table.topLevelItem(index)->text(0).startsWith(name)) {
            return table.topLevelItem(index);
        }
    }
    return nullptr;
}

// The entry of the library's Bundled section with this text; nullptr if there is none.
QTreeWidgetItem* BundledItem(const LibraryPanel& library, const QString& text) {
    for (int index = 0; index < library.BundledSection()->childCount(); ++index) {
        if (library.BundledSection()->child(index)->text(0) == text) {
            return library.BundledSection()->child(index);
        }
    }
    return nullptr;
}

// Renders a 10 x 10 scene area at 1:1 and returns its center pixel.
QColor PixelAt(QGraphicsScene& scene, const QPointF& scene_point) {
    QImage image(10, 10, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    scene.render(&painter, QRectF(0, 0, 10, 10), QRectF(scene_point - QPointF(5, 5), QSizeF(10, 10)));
    painter.end();
    return image.pixelColor(5, 5);
}

QPalette Palette(const QColor& window, const QColor& base) {
    QPalette palette = QApplication::palette();
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::Base, base);
    return palette;
}

}  // namespace

class OrchestrationTabTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_ = std::make_unique<test::TempDirectory>();
        sink_ = std::make_shared<test::CollectingSink>();
        tab_ = std::make_unique<OrchestrationTab>(Reporter(sink_));
        tab_->resize(1200, 700);
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        tab_.reset();
        temp_.reset();
    }

    void ShowsTheNodesWhereTheSspGeometryPlacesThem() {
        // SSP's y grows upwards, so the canvas position of a node is (min x, -max y).
        QVERIFY(OpenThreeNodes());

        // The easySSP layout is scaled down uniformly so that the nodes, drawn at their natural size, stay readable at
        // Fit; the closest nodes keep the column gap.
        QCOMPARE(tab_->Scene()->Nodes().size(), std::size_t {3});
        const double scale = tab_->Mapping().scale;
        QVERIFY(scale < 1.0);
        QCOMPARE(tab_->Scene()->Node("source")->pos(), QPointF(-704.0 * scale, -51.0 * scale));
        QCOMPARE(tab_->Scene()->Node("sensor")->pos(), QPointF(-133.5 * scale, -44.5 * scale));
        QCOMPARE(tab_->Scene()->Node("view")->pos(), QPointF(838.927918 * scale, 33.076269 * scale));
        const NodeItem* source = tab_->Scene()->Node("source");
        QVERIFY(tab_->Scene()->Node("sensor")->pos().x() >= source->pos().x() + source->Size().width() + editor::kLayoutColumnGap - 1e-6);
        QCOMPARE(tab_->Scene()->Node("sensor")->Content().kind, cosim::NodeKind::kFmu);
        QCOMPARE(tab_->Scene()->Node("view")->Content().kind, cosim::NodeKind::kVisualizer);
    }

    void ShowsOneRowPerLogicalOsmpPort() {
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        const auto source = tab_->Scene()->Node("source")->PortItems();
        const auto sensor = tab_->Scene()->Node("sensor")->PortItems();
        const auto view = tab_->Scene()->Node("view")->PortItems();
        // Three SSD connectors per port, one row each.
        QCOMPARE(source.size(), std::size_t {1});
        QCOMPARE(sensor.size(), std::size_t {2});
        QCOMPARE(view.size(), std::size_t {2});
        QCOMPARE(QString::fromStdString(sensor[0]->Port().name), QStringLiteral("OSMPSensorViewIn"));
        QCOMPARE(QString::fromStdString(sensor[0]->Port().message_type), QStringLiteral("SensorView"));
        QCOMPARE(QString::fromStdString(sensor[1]->Port().name), QStringLiteral("OSMPSensorDataOut"));
        QVERIFY(sensor[0]->toolTip().contains(QStringLiteral("OSMPSensorViewIn - SensorView")));
        // Inputs attach on the left edge, outputs on the right one.
        const NodeItem* node = tab_->Scene()->Node("sensor");
        QCOMPARE(node->PortAnchor(ssp::PortDirection::kInput, "OSMPSensorViewIn")->x(), node->pos().x());
        QCOMPARE(node->PortAnchor(ssp::PortDirection::kOutput, "OSMPSensorDataOut")->x(), node->pos().x() + node->Size().width());
        QVERIFY(!node->PortAnchor(ssp::PortDirection::kInput, "OSMPSensorViewIn.base.lo").has_value());
        QVERIFY(!node->PortAnchor(ssp::PortDirection::kOutput, "OSMPSensorViewIn").has_value());
    }

    void DrawsTheConnectionsAndMarksTheGroundTruthInput() {
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        QCOMPARE(tab_->Scene()->Connections().size(), std::size_t {3});
        const auto view = tab_->Scene()->Node("view")->PortItems();
        QVERIFY(!view[0]->Port().ground_truth);
        QVERIFY(view[1]->Port().ground_truth);  // groundTruthInput="OSMPIn[2]"
        QCOMPARE(QString::fromStdString(view[0]->Port().message_type), QStringLiteral("SensorData"));
        QCOMPARE(QString::fromStdString(view[1]->Port().message_type), QStringLiteral("SensorView"));
        QVERIFY(view[1]->toolTip().contains(QStringLiteral("ground-truth")));
        ConnectionItem* connection = tab_->Scene()->Connections().front();
        QVERIFY(connection->toolTip().contains(QStringLiteral("source.OSMPSensorViewOut -> sensor.OSMPSensorViewIn (SensorView)")));
        // A click a few pixels next to the line selects it (the hit area is wider than the line, and bounds it).
        const QPointF middle = connection->path().pointAtPercent(0.5);
        QVERIFY(tab_->Scene()->items(middle + QPointF(0.0, 3.0)).contains(connection));
        QVERIFY(connection->boundingRect().contains(connection->shape().boundingRect()));
        QCOMPARE(connection->path().elementAt(0).x, tab_->Scene()->Node("source")->PortAnchor(ssp::PortDirection::kOutput, "OSMPSensorViewOut")->x());
    }

    void NothingSelectedShowsTheSystemSettings() {
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        QCOMPARE(tab_->Properties()->Title(), QStringLiteral("three_nodes"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("End time (s)")), QStringLiteral("50"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Start time (s)")), QStringLiteral("0"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Pacing")), QStringLiteral("Not set"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("End type")), QStringLiteral("End time"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Components")), QStringLiteral("3"));
        // The fixture sets "mounting_pos_x", which the sensor FMU does not have (a Warning of CheckSystem()). The summary
        // is in the status bar only; the system view lists only problems of the system itself (none here).
        QCOMPARE(tab_->StatusText(), QStringLiteral("three_nodes.ssd - 0 errors, 1 warning"));
        QVERIFY(tab_->Properties()->Property(QStringLiteral("Status")).isEmpty());
        QVERIFY(tab_->Properties()->Property(QStringLiteral("Problems")).isEmpty());
    }

    void TheSystemViewListsTheProblemsOfTheSystemItself() {
        // A problem of the system itself (no visualizer) is listed in the system view, which has no summary row.
        QVERIFY(tab_->NewSystem());
        QVERIFY(tab_->AddFmu(QString::fromStdString(TestFmu("TestSource").u8string()), QPointF(0, 0)));
        tab_->Scene()->clearSelection();
        QTRY_VERIFY(tab_->Properties()->Property(QStringLiteral("Problems")).contains(QStringLiteral("no visualizer")));
        QVERIFY(tab_->Properties()->Property(QStringLiteral("Status")).isEmpty());
    }

    void SelectingANodeShowsItsParametersWithTheFmuDefaults() {
        // Values from the SSD in bold, the FMU's defaults greyed, unknown values marked.
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        tab_->Scene()->SelectComponent("sensor");

        PropertiesPanel* properties = tab_->Properties();
        QCOMPARE(properties->Title(), QStringLiteral("sensor"));
        QCOMPARE(properties->Property(QStringLiteral("Kind")), QStringLiteral("FMU"));
        QCOMPARE(properties->Property(QStringLiteral("FMU file")), QStringLiteral("TestSensor.fmu"));
        QCOMPARE(properties->Property(QStringLiteral("Step size")), QStringLiteral("default 0.1 s (10 Hz)"));
        const QTreeWidget& table = *properties->Table();
        QTreeWidgetItem* set = Row(table, QStringLiteral("warning_at"));
        QVERIFY(set != nullptr);
        QCOMPARE(set->text(PropertiesPanel::kValueColumn), QStringLiteral("2.5"));
        QVERIFY(set->font(PropertiesPanel::kValueColumn).bold());
        QVERIFY(set->toolTip(PropertiesPanel::kValueColumn).contains(QStringLiteral("Default: -1")));
        QTreeWidgetItem* default_value = Row(table, QStringLiteral("error_at"));
        QVERIFY(default_value != nullptr);
        QCOMPARE(default_value->text(PropertiesPanel::kValueColumn), QStringLiteral("-1"));
        QVERIFY(!default_value->font(PropertiesPanel::kValueColumn).bold());
        QCOMPARE(default_value->foreground(PropertiesPanel::kValueColumn).color(), table.palette().color(QPalette::PlaceholderText));
        QTreeWidgetItem* label = Row(table, QStringLiteral("label"));
        QVERIFY(label != nullptr);
        QCOMPARE(label->text(PropertiesPanel::kTypeColumn), QStringLiteral("String"));
        QTreeWidgetItem* unknown = table.topLevelItem(table.topLevelItemCount() - 1);
        QCOMPARE(unknown->text(PropertiesPanel::kNameColumn), QStringLiteral("mounting_pos_x"));
        QVERIFY(unknown->toolTip(PropertiesPanel::kNameColumn).contains(QStringLiteral("no parameter of this name")));

        tab_->Scene()->SelectComponent("source");
        QCOMPARE(properties->Property(QStringLiteral("Step size")), QStringLiteral("0.1 s (10 Hz)"));
        QCOMPARE(Row(*properties->Table(), QStringLiteral("label"))->text(PropertiesPanel::kValueColumn), QStringLiteral("scenario"));
    }

    void TheVisualizerListsItsInputsWithTheGroundTruthSource() {
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        tab_->Scene()->SelectComponent("view");

        const QTreeWidget& table = *tab_->Properties()->Table();
        QCOMPARE(table.topLevelItemCount(), 2);
        QCOMPARE(table.topLevelItem(0)->text(PropertiesPanel::kValueColumn), QStringLiteral("sensor.OSMPSensorDataOut"));
        QCOMPARE(table.topLevelItem(1)->text(PropertiesPanel::kNameColumn), QStringLiteral("OSMPIn[2] (ground truth)"));
        QCOMPARE(table.topLevelItem(1)->text(PropertiesPanel::kTypeColumn), QStringLiteral("SensorView"));
    }

    void SelectingAConnectionShowsItsPorts() {
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());

        tab_->Scene()->SelectConnection(1);

        QCOMPARE(tab_->Scene()->SelectedConnection(), std::optional<std::size_t>(1));
        QCOMPARE(tab_->Properties()->Title(), QStringLiteral("Connection"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("From")), QStringLiteral("sensor.OSMPSensorDataOut"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("To")), QStringLiteral("view.OSMPIn[1]"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Message type")), QStringLiteral("SensorData"));
    }

    void ThePropertiesSayReadingUntilTheInterfaceIsRead() {
        // The canvas appears at once from the SSD; the FMU's interface follows.
        QVERIFY(OpenThreeNodes());
        tab_->Scene()->SelectComponent("sensor");
        if (!tab_->InterfacesComplete()) {
            QCOMPARE(tab_->Properties()->Note()->text(), QStringLiteral("Reading FMU..."));
        }
        QVERIFY(WaitForInterfaces());
        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("sensor"));  // kept across the refresh
        QVERIFY(tab_->Properties()->Note()->text() != QStringLiteral("Reading FMU..."));
    }

    void MissingFmusAreProblemsOnTheirNodesAndInTheSummary() {
        // Badges and tooltips on the nodes, a summary, and the Check Configuration list; nothing pushed to the reporter.
        QVERIFY(OpenThreeNodes(false));
        QVERIFY(WaitForInterfaces());

        QCOMPARE(tab_->Scene()->Node("source")->Content().severity, std::optional<report::Severity>(report::Severity::kError));
        QVERIFY(tab_->Scene()->Node("source")->toolTip().contains(QStringLiteral("not found")));
        QVERIFY(!tab_->Scene()->Node("view")->Content().severity.has_value());
        QCOMPARE(tab_->StatusText(), QStringLiteral("three_nodes.ssd - 2 errors, 0 warnings"));
        QCOMPARE(sink_->Count(report::Severity::kError), std::size_t {0});

        tab_->CheckConfigurationAction()->trigger();

        ProblemsDialog* dialog = tab_->GetProblemsDialog();
        QVERIFY(dialog != nullptr);
        QVERIFY(dialog->isVisible());
        QCOMPARE(dialog->List()->topLevelItemCount(), 2);
        QCOMPARE(dialog->List()->topLevelItem(0)->text(ProblemsDialog::kWhereColumn), QStringLiteral("source"));
        QCOMPARE(dialog->Summary()->text(), QStringLiteral("2 errors, 0 warnings"));
        dialog->close();
    }

    void OneFmuFileOfTwoNodesIsOneProblem() {
        // The problem of an FMU file is listed once for every node that uses it.
        const std::filesystem::path ssd = temp_->Path() / "shared.ssd";
        std::string text = ReadFixture();
        text.replace(text.find("fmus/TestSource.fmu"), std::string("fmus/TestSource.fmu").size(), "fmus/Missing.fmu");
        text.replace(text.find("fmus/TestSensor.fmu"), std::string("fmus/TestSensor.fmu").size(), "fmus/Missing.fmu");
        std::ofstream(ssd) << text;
        QVERIFY(tab_->OpenSystem(Path(ssd)));
        QVERIFY(WaitForInterfaces());

        QCOMPARE(tab_->Problems().size(), std::size_t {1});
        QCOMPARE(tab_->Problems().front().components.size(), std::size_t {2});
        QVERIFY(tab_->Scene()->Node("source")->Content().severity.has_value());
        QVERIFY(tab_->Scene()->Node("sensor")->Content().severity.has_value());
    }

    void APaletteChangeRepaintsTheCanvasInTheNewColors() {
        // The canvas takes its colors from the palette, so switching it at run time recolors everything.
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());
        SystemScene& scene = *tab_->Scene();
        const NodeItem* node = scene.Node("sensor");
        // A point of the canvas between grid points, and a point of the node's body below its last port row.
        const QPointF canvas(-24.0 * 20 + 12.0, -24.0 * 10 + 12.0);
        const QPointF body = node->pos() + QPointF(node->Size().width() / 2.0, node->Size().height() - 3.0);

        tab_->View()->setPalette(Palette(QColor(240, 240, 240), QColor(255, 255, 255)));
        QCOMPARE(PixelAt(scene, canvas), QColor(240, 240, 240));
        QCOMPARE(PixelAt(scene, body), QColor(255, 255, 255));

        tab_->View()->setPalette(Palette(QColor(40, 42, 46), QColor(25, 26, 28)));
        QCOMPARE(PixelAt(scene, canvas), QColor(40, 42, 46));
        QCOMPARE(PixelAt(scene, body), QColor(25, 26, 28));
    }

    void ZoomIsLimitedAndFitShowsEverything() {
        QVERIFY(OpenThreeNodes());
        tab_->show();
        QVERIFY(QTest::qWaitForWindowExposed(tab_.get()));
        SystemCanvasView& view = *tab_->View();

        view.SetZoom(10.0);
        QCOMPARE(view.Zoom(), SystemCanvasView::kMaximumZoom);
        view.SetZoom(0.01);
        QCOMPARE(view.Zoom(), SystemCanvasView::kMinimumZoom);

        view.FitAll();
        QVERIFY(view.Zoom() <= 1.0);
        const QRectF visible = view.mapToScene(view.viewport()->rect()).boundingRect();
        QVERIFY2(visible.adjusted(-1.0, -1.0, 1.0, 1.0).contains(tab_->Scene()->itemsBoundingRect()), "the whole system is visible after Fit");
    }

    void ClickingANodeSelectsItWithoutAnEdit() {
        // The press selects the node, and the properties panel showing it may get wider and narrow the canvas, so that
        // the view scrolls under the still mouse. The view then replays the press as a mouse move, which must not drag
        // the node: Undo offered "Move sensor" and Run asked to save, although nothing had changed.
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());
        tab_->show();
        QVERIFY(QTest::qWaitForWindowExposed(tab_.get()));
        SystemCanvasView& view = *tab_->View();
        view.SetZoom(1.0);
        const QPointF start = tab_->Scene()->Node("sensor")->pos();
        const NodeItem* sensor = tab_->Scene()->Node("sensor");
        view.centerOn(sensor->mapToScene(QPointF(sensor->Size().width() / 2.0, 6.0)));
        const QPoint header = view.mapFromScene(sensor->mapToScene(QPointF(sensor->Size().width() / 2.0, 6.0)));

        QTest::mousePress(view.viewport(), Qt::LeftButton, Qt::NoModifier, header);
        QVERIFY(view.horizontalScrollBar()->maximum() > view.horizontalScrollBar()->value());
        view.horizontalScrollBar()->setValue(view.horizontalScrollBar()->value() + 5);
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, Qt::NoModifier, header);

        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("sensor"));
        QCOMPARE(tab_->Scene()->Node("sensor")->pos(), start);
        QVERIFY(!tab_->UndoAction()->isEnabled());
        QVERIFY(!tab_->IsModified());
    }

    void FitShowsAnEasySspLayoutReadably() {
        // Without the scale, Fit showed this layout at about 0.37 and its text was unreadable.
        QVERIFY(OpenThreeNodes());
        QVERIFY(WaitForInterfaces());
        tab_->show();
        QVERIFY(QTest::qWaitForWindowExposed(tab_.get()));

        tab_->View()->FitAll();

        QVERIFY2(tab_->View()->Zoom() >= 0.6, qPrintable(QStringLiteral("zoom %1").arg(tab_->View()->Zoom())));
    }

    void TheLibraryListsBuiltInsRecentAndBundledFmus() {
        // Built-ins, Recent FMUs (kept in the settings), and Bundled only when there are some.
        QSettings settings(Path(temp_->Path() / "settings.ini"), QSettings::IniFormat);
        tab_->SetSettings(&settings);
        const LibraryPanel& library = *tab_->Library();
        QCOMPARE(library.Tree()->topLevelItem(0)->childCount(), 3);
        QCOMPARE(library.Tree()->topLevelItem(0)->child(0)->text(0), QStringLiteral("Visualizer"));
        QCOMPARE(library.Tree()->topLevelItem(0)->child(2)->text(0), QStringLiteral("Trace Player"));
        QVERIFY(library.BundledSection()->isHidden());
        // Empty state: a hint that cannot be selected, dragged or double-clicked.
        QVERIFY(library.ShowsRecentFmusHint());
        QCOMPARE(library.RecentSection()->childCount(), 1);
        QTreeWidgetItem* hint = library.RecentSection()->child(0);
        QCOMPARE(hint->text(0), QStringLiteral("FMUs you add appear here"));
        QCOMPARE(hint->flags(), Qt::ItemFlags(Qt::NoItemFlags));
        const QSignalSpy activated(tab_->Library(), &LibraryPanel::EntryActivated);
        emit library.Tree()->itemDoubleClicked(hint, 0);
        QCOMPARE(activated.count(), 0);

        tab_->AddLibraryFmu(Path(TestFmu("TestSensor")));
        tab_->AddLibraryFmu(Path(TestFmu("TestSource")));
        tab_->AddLibraryFmu(Path(TestFmu("TestSensor")));

        QVERIFY(!library.ShowsRecentFmusHint());
        QCOMPARE(library.RecentSection()->childCount(), 2);
        QCOMPARE(library.RecentSection()->child(0)->text(0), QStringLiteral("TestSensor"));
        QCOMPARE(tab_->RecentFmus().size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(library.RecentSection()->child(0)->toolTip(0).contains(QStringLiteral("\n")), kInterfaceTimeoutMilliseconds);

        OrchestrationTab other(std::make_shared<report::Reporter>());
        other.SetSettings(&settings);
        QCOMPARE(other.RecentFmus(), tab_->RecentFmus());

        tab_->SetBundledFmus({Path(TestFmu("TestTraffic"))});
        QVERIFY(!library.BundledSection()->isHidden());
        QCOMPARE(library.BundledSection()->childCount(), 1);
    }

    void TheBundledSectionShowsTheLidarWithItsGpuRequirement() {
        // The FMUs staged in the build tree, shown by their display names; the tooltip has the description,
        // what the FMU needs to run and its file.
#ifndef VECOSIM_BUNDLED_LIDAR
        QSKIP("The bundled lidar model is not staged (64-bit Linux and Windows only, needs Git LFS).");
#endif
        const QString lidar = Path(std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR) / "lidar_32layer.fmu");
        QVERIFY(ListBuildTreeBundledFmus().contains(lidar));

        const LibraryPanel& library = *tab_->Library();
        QVERIFY(!library.BundledSection()->isHidden());
        QTRY_VERIFY_WITH_TIMEOUT(BundledItem(library, QStringLiteral("Lidar 32 layer")) != nullptr, kInterfaceTimeoutMilliseconds);
        const QString tooltip = BundledItem(library, QStringLiteral("Lidar 32 layer"))->toolTip(0);
        QVERIFY2(tooltip.contains(QStringLiteral("Requires an NVIDIA GPU")), qPrintable(tooltip));
        QVERIFY2(tooltip.contains(QStringLiteral("32-layer spinning lidar")), qPrintable(tooltip));
        QVERIFY2(tooltip.endsWith(lidar), qPrintable(tooltip));
    }

    void TheBundledSectionShowsEsminiByItsName() {
#ifndef VECOSIM_BUNDLED_ESMINI
        QSKIP("The bundled esmini FMU is not built (VECOSIM_BUILD_ESMINI is OFF).");
#endif
        const QString esmini = Path(std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR) / "esmini.fmu");
        QVERIFY(ListBuildTreeBundledFmus().contains(esmini));

        const LibraryPanel& library = *tab_->Library();
        // Its file is also named esmini: wait for the description from the table of bundled FMUs.
        const auto described = [&library] {
            const QTreeWidgetItem* item = BundledItem(library, QStringLiteral("esmini"));
            return item != nullptr && item->toolTip(0).contains(QStringLiteral("OpenSCENARIO"));
        };
        QTRY_VERIFY_WITH_TIMEOUT(described(), kInterfaceTimeoutMilliseconds);
        const QString tooltip = BundledItem(library, QStringLiteral("esmini"))->toolTip(0);
        QVERIFY2(tooltip.endsWith(esmini), qPrintable(tooltip));
        QVERIFY(!tooltip.contains(QStringLiteral("NVIDIA")));
    }

    void LockingShowsTheBannerAndDisablesRun() {
        // While a run is active, the banner offers Stop and Run is disabled.
        QVERIFY(!tab_->RunAction()->isEnabled());
        QVERIFY(OpenThreeNodes());
        QVERIFY(tab_->RunAction()->isEnabled());
        QVERIFY(!tab_->StopAction()->isEnabled());
        QVERIFY(tab_->LockBanner()->isHidden());
        const QSignalSpy runs(tab_.get(), &OrchestrationTab::RunRequested);
        const QSignalSpy stops(tab_.get(), &OrchestrationTab::StopRequested);

        tab_->RunAction()->trigger();
        tab_->SetLocked(true);

        QCOMPARE(runs.count(), 1);
        QVERIFY(!tab_->LockBanner()->isHidden());
        QVERIFY(!tab_->RunAction()->isEnabled());
        QVERIFY(tab_->StopAction()->isEnabled());
        tab_->StopAction()->trigger();
        QCOMPARE(stops.count(), 1);

        // The running system stays shown while the run is active.
        QVERIFY(!tab_->OpenSystem(Path(SourceDirectory() / "examples" / "systems" / "dummy_sensor" / "dummy_sensor.ssd")));
        QCOMPARE(tab_->Scene()->Nodes().size(), std::size_t {3});

        tab_->SetLocked(false);
        QVERIFY(tab_->LockBanner()->isHidden());
        QVERIFY(tab_->RunAction()->isEnabled());
    }

    void OpensTheDummySensorTestSystem() {
        QVERIFY(tab_->OpenSystem(Path(SourceDirectory() / "tests" / "data" / "systems" / "dummy_sensor" / "dummy_sensor.ssd")));

        QCOMPARE(tab_->Scene()->Nodes().size(), std::size_t {4});
        QCOMPARE(tab_->Scene()->Connections().size(), std::size_t {4});
        // The source is drawn left of the sensor, the visualizer above the trace writer (SSP y up).
        QVERIFY(tab_->Scene()->Node("source")->pos().x() < tab_->Scene()->Node("sensor")->pos().x());
        QVERIFY(tab_->Scene()->Node("view")->pos().y() < tab_->Scene()->Node("trace writer")->pos().y());
        const auto view = tab_->Scene()->Node("view")->PortItems();
        QCOMPARE(view.size(), std::size_t {2});
        QVERIFY(std::any_of(view.begin(), view.end(), [](const PortItem* port) { return port->Port().ground_truth; }));
    }

    void AFileWithErrorsDoesNotOpenAndKeepsTheOpenSystem() {
        QVERIFY(OpenThreeNodes());
        const std::filesystem::path broken = temp_->Path() / "broken.ssd";
        std::ofstream(broken) << "<not an ssd";

        QVERIFY(!tab_->OpenSystem(Path(broken)));

        QVERIFY(sink_->Count(report::Severity::kError) > 0);
        QCOMPARE(tab_->Scene()->Nodes().size(), std::size_t {3});
        QVERIFY(tab_->SystemPath().endsWith(QStringLiteral("three_nodes.ssd")));
    }

    static void EverySsdOfTheTestDataThatOpensIsShown() {
        // Every readable SSD under tests/data shows one node per component without a crash.
        int opened = 0;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(SourceDirectory() / "tests" / "data" / "ssp")) {
            if (entry.path().extension() != ".ssd") {
                continue;
            }
            OrchestrationTab tab(std::make_shared<report::Reporter>());
            if (!tab.OpenSystem(Path(entry.path()))) {
                continue;
            }
            ++opened;
            QCOMPARE(tab.Scene()->Nodes().size(), tab.Document()->components.size());
            for (const NodeItem* node : tab.Scene()->Nodes()) {
                QVERIFY(node->Size().width() >= 1.0);
            }
        }
        QVERIFY(opened >= 3);
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    static std::string ReadFixture() {
        std::ifstream file(SourceDirectory() / "tests" / "data" / "ssp" / "canvas" / "three_nodes.ssd");
        return {(std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()};
    }

    // Copies the fixture into the temporary folder, with the test FMUs next to it unless with_fmus is false.
    bool OpenThreeNodes(const bool with_fmus = true) {
        const std::filesystem::path folder = temp_->Path();
        std::filesystem::create_directories(folder / "fmus");
        std::ofstream(folder / "three_nodes.ssd") << ReadFixture();
        if (with_fmus) {
            for (const char* fmu : {"TestSource", "TestSensor"}) {
                std::filesystem::copy_file(TestFmu(fmu), folder / "fmus" / (std::string(fmu) + ".fmu"), std::filesystem::copy_options::overwrite_existing);
            }
        }
        return tab_->OpenSystem(Path(folder / "three_nodes.ssd"));
    }

    // Lists the FMUs staged in the build tree in the library's Bundled section, as the application does.
    QStringList ListBuildTreeBundledFmus() {
        QStringList fmus;
        for (const auto& fmu : platform::FindBundledFmus(temp_->Path() / "bin", std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR))) {
            fmus << Path(fmu);
        }
        tab_->SetBundledFmus(fmus);
        return fmus;
    }

    bool WaitForInterfaces() {
        return QTest::qWaitFor([this] { return tab_->InterfacesComplete(); }, kInterfaceTimeoutMilliseconds);
    }

    std::unique_ptr<test::TempDirectory> temp_;
    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<OrchestrationTab> tab_;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::OrchestrationTabTest)
#include "orchestration_tab_test.moc"
