// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/main_window.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QFile>
#include <QLabel>
#include <QLayout>
#include <QMenuBar>
#include <QMimeData>
#include <QRadioButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "about/online_help.h"
#include "gui/about_dialog.h"
#include "gui/camera_image_window.h"
#include "gui/camera_section.h"
#include "gui/cameras_panel.h"
#include "gui/collapsible_section.h"
#include "gui/detected_object_section.h"
#include "gui/detected_objects_panel.h"
#include "gui/lighting_panel.h"
#include "gui/live_session.h"
#include "gui/menu_scroll_area.h"
#include "gui/orchestration_tab.h"
#include "gui/playback_bar.h"
#include "gui/scene_view.h"
#include "gui/sensor_section.h"
#include "gui/sensors_panel.h"
#include "gui/settings_dialog.h"
#include "gui/settings_store.h"
#include "gui/sidebar_form.h"
#include "gui/streams_panel.h"
#include "gui/tcp_session.h"
#include "gui/trace_session.h"
#include "gui/view_options_panel.h"
#include "gui/visualizing_elements_panel.h"
#include "net/zmq_test_sender.h"
#include "scene/default_camera.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"
#include "version.h"

namespace vecosim::gui {

namespace {

constexpr int kWaitMilliseconds = 5000;

// Copies the synthetic three-node system of the canvas tests into a folder, without its FMUs.
std::filesystem::path CopyFixture(const std::filesystem::path& folder) {
    const std::filesystem::path ssd = folder / "three_nodes.ssd";
    std::filesystem::copy_file(std::filesystem::u8path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "ssp" / "canvas" / "three_nodes.ssd", ssd,
                               std::filesystem::copy_options::overwrite_existing);
    return ssd;
}

class RecordingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, const std::size_t /*occurrences*/) override { reports_.push_back(report); }

    [[nodiscard]] const std::vector<report::Report>& Reports() const { return reports_; }

   private:
    std::vector<report::Report> reports_;
};

// The actions of the Help menu, the last menu of the menu bar.
QList<QAction*> HelpMenuActions(const MainWindow& window) {
    const auto menus = window.menuBar()->actions();
    return !menus.isEmpty() && menus.last()->menu() != nullptr ? menus.last()->menu()->actions() : QList<QAction*> {};
}

// A SensorData message whose host vehicle (id 7) stands at host_x, next to another moving object (id 3).
std::string SerializedSensorDataWithHost(const std::int64_t seconds, const double host_x) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    auto* ground_truth = sensor_data.add_sensor_view()->mutable_global_ground_truth();
    ground_truth->mutable_host_vehicle_id()->set_value(7);
    ground_truth->add_moving_object()->mutable_id()->set_value(3);
    auto* host = ground_truth->add_moving_object();
    host->mutable_id()->set_value(7);
    host->mutable_base()->mutable_position()->set_x(host_x);
    return sensor_data.SerializeAsString();
}

// A SensorData message whose host vehicle (id 0) is only named by the sensor view, not by the ground truth.
std::string SerializedSensorDataWithSensorViewHost(const double host_x) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(1);
    auto* sensor_view = sensor_data.add_sensor_view();
    sensor_view->mutable_host_vehicle_id()->set_value(0);
    auto* ground_truth = sensor_view->mutable_global_ground_truth();
    ground_truth->add_moving_object()->mutable_id()->set_value(3);
    auto* host = ground_truth->add_moving_object();
    host->mutable_id()->set_value(0);
    host->mutable_base()->mutable_position()->set_x(host_x);
    return sensor_data.SerializeAsString();
}

// A SensorData message with the detections of the given lidar sensors.
std::string SerializedSensorDataWithLidars(const std::int64_t seconds, const std::vector<std::uint64_t>& lidar_ids) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    sensor_data.add_sensor_view()->mutable_global_ground_truth()->add_moving_object()->mutable_id()->set_value(1);
    for (const std::uint64_t id : lidar_ids) {
        sensor_data.mutable_feature_data()->add_lidar_sensor()->mutable_header()->mutable_sensor_id()->set_value(id);
    }
    return sensor_data.SerializeAsString();
}

// A SensorData message with the given number of detected moving objects.
std::string SerializedSensorDataWithDetectedObjects(const std::int64_t seconds, const int moving_objects) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    sensor_data.add_sensor_view()->mutable_global_ground_truth()->add_moving_object()->mutable_id()->set_value(1);
    for (int i = 0; i < moving_objects; ++i) {
        sensor_data.add_moving_object()->mutable_base()->mutable_position()->set_x(10.0 * (i + 1));
    }
    return sensor_data.SerializeAsString();
}

// A SensorData message with a 2 x 1 RGB_U8 image for each of the given cameras.
std::string SerializedSensorDataWithCameras(const std::int64_t seconds, const std::vector<std::uint64_t>& camera_ids) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(seconds);
    auto* sensor_view = sensor_data.add_sensor_view();
    sensor_view->mutable_global_ground_truth()->add_moving_object()->mutable_id()->set_value(1);
    for (const std::uint64_t id : camera_ids) {
        auto* camera = sensor_view->add_camera_sensor_view();
        auto* configuration = camera->mutable_view_configuration();
        configuration->mutable_sensor_id()->set_value(id);
        configuration->set_number_of_pixels_horizontal(2);
        configuration->set_number_of_pixels_vertical(1);
        configuration->add_channel_format(osi3::CameraSensorViewConfiguration::CHANNEL_FORMAT_RGB_U8_LIN);
        camera->set_image_data(std::string(6, static_cast<char>(seconds)));
    }
    return sensor_data.SerializeAsString();
}

}  // namespace

class MainWindowTest : public QObject {
    Q_OBJECT

   private slots:

    static void HasTitleAndOpenTraceAction() {
        const MainWindow window(std::make_shared<report::Reporter>());

        QCOMPARE(window.windowTitle(), QStringLiteral("Vecosim"));
        const auto actions = window.menuBar()->findChildren<QAction*>();
        QVERIFY(std::any_of(actions.cbegin(), actions.cend(), [](const QAction* action) { return action->shortcut() == QKeySequence(QKeySequence::Open); }));
    }

    static void PlaybackBarIsDisabledWithoutTrace() {
        const MainWindow window(std::make_shared<report::Reporter>());

        const auto* bar = window.findChild<PlaybackBar*>();
        QVERIFY(bar != nullptr);
        QVERIFY(!bar->isEnabled());
    }

    static void HasSettingsActionWithPreferencesRole() {
        const MainWindow window(std::make_shared<report::Reporter>());

        const auto actions = window.menuBar()->findChildren<QAction*>();
        QVERIFY(std::any_of(actions.cbegin(), actions.cend(), [](const QAction* action) { return action->menuRole() == QAction::PreferencesRole; }));
    }

    static void OpensOneSettingsWindow() {
        MainWindow window(std::make_shared<report::Reporter>());

        window.ShowSettings();
        window.ShowSettings();

        QCOMPARE(window.findChildren<SettingsDialog*>().size(), 1);
    }

    static void LoadsAndSavesLightingOptions() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        visualization::LightingOptions stored;
        stored.mode = visualization::LightingMode::kLightFromViewPoint;
        SaveLightingOptions(settings, stored);

        const MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* panel = window.findChild<LightingPanel*>();
        QCOMPARE(panel->Options().mode, visualization::LightingMode::kLightFromViewPoint);

        for (auto* button : panel->findChildren<QRadioButton*>()) {
            if (button->text() == QStringLiteral("Directional light")) {
                button->setChecked(true);
            }
        }
        QCOMPARE(LoadLightingOptions(settings).mode, visualization::LightingMode::kDirectionalLight);
    }

    static void ViewSectionComesFirstInTheLeftMenu() {
        const MainWindow window(std::make_shared<report::Reporter>());
        const auto* view_options = window.findChild<ViewOptionsPanel*>();
        const auto* lighting = window.findChild<LightingPanel*>();
        const auto* elements = window.findChild<VisualizingElementsPanel*>();
        QVERIFY(view_options != nullptr);

        const QLayout* menu = view_options->parentWidget()->layout();
        QVERIFY(menu->indexOf(view_options) < menu->indexOf(lighting));
        QVERIFY(menu->indexOf(lighting) < menu->indexOf(elements));
    }

    static void LoadsAndSavesCameraSettings() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        SaveCameraSettings(settings, {scene::CameraMode::kFirstPerson, 0.4F});

        const MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* panel = window.findChild<ViewOptionsPanel*>();
        QCOMPARE(panel->Settings().mode, scene::CameraMode::kFirstPerson);
        QCOMPARE(panel->Settings().speed, 0.4F);

        for (auto* button : panel->findChildren<QRadioButton*>()) {
            if (button->text() == QStringLiteral("Pan && rotate")) {
                button->setChecked(true);
            }
        }
        panel->findChild<QSlider*>()->setValue(70);

        const scene::CameraSettings saved = LoadCameraSettings(settings);
        QCOMPARE(saved.mode, scene::CameraMode::kPanAndRotate);
        QCOMPARE(saved.speed, 0.7F);
    }

    static void OpeningATraceShowsTheDefaultViewBehindTheHost() {
        const test::TempDirectory directory;
        const auto first = directory.Path() / "first_sd_.osi";
        const auto second = directory.Path() / "second_sd_.osi";
        test::WriteTraceFile(first, {SerializedSensorDataWithHost(1, 10.0)});
        test::WriteTraceFile(second, {SerializedSensorDataWithHost(1, 50.0)});
        MainWindow window(std::make_shared<report::Reporter>());
        auto* combo = window.findChild<ViewOptionsPanel*>()->findChild<QComboBox*>();
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(first.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));

        QCOMPARE(combo->count(), 2);
        QCOMPARE(combo->currentText(), QStringLiteral("7 (host)"));
        const scene::Camera expected = scene::DefaultObjectCamera(scene::TargetPose {{10.0F, 0.0F, 0.0F}, glm::mat3(1.0F), glm::vec3(0.0F)});
        QVERIFY(glm::length(window.GetSceneView()->GetCamera().Eye() - expected.Eye()) < 1e-3F);

        // Another trace starts again at the default view, behind its host vehicle.
        window.GetSceneView()->SetCameraMode(scene::CameraMode::kPanAndRotate);
        window.GetSceneView()->SetTrackedObject(3);
        window.OpenTrace(QString::fromStdString(second.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));

        QVERIFY(glm::length(window.GetSceneView()->GetCamera().Center() - glm::vec3(50.0F, 0.0F, 0.0F)) < 1e-3F);
        QCOMPARE(window.GetSceneView()->TrackedObject(), std::optional<std::uint64_t>(7));
    }

    static void LoadsAndSavesSceneVisibility() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        visualization::SceneVisibility stored;
        stored.lanes = true;
        stored.bounding_boxes = true;
        SaveSceneVisibility(settings, stored);

        const MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* elements = window.findChild<VisualizingElementsPanel*>();
        auto* lighting = window.findChild<LightingPanel*>();
        QVERIFY(elements != nullptr);
        QVERIFY(elements->Options().lanes);
        QVERIFY(lighting->ShowBoundingBoxes());

        for (auto* box : elements->findChildren<QCheckBox*>()) {
            if (box->text() == QStringLiteral("Lane boundaries")) {
                box->setChecked(true);
            }
        }
        for (auto* box : lighting->findChildren<QCheckBox*>()) {
            if (box->text() == QStringLiteral("Show bounding boxes")) {
                box->setChecked(false);
            }
        }

        const visualization::SceneVisibility saved = LoadSceneVisibility(settings);
        QVERIFY(saved.lanes);
        QVERIFY(saved.lane_boundaries);
        QVERIFY(!saved.bounding_boxes);
    }

    static void SavesSettingsWindowChanges() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        MainWindow window(std::make_shared<report::Reporter>(), &settings);

        window.ShowSettings();
        auto* dialog = window.findChild<SettingsDialog*>();
        dialog->findChildren<QComboBox*>().at(0)->setCurrentIndex(1);  // sky options: partially cloudy

        QCOMPARE(LoadRenderOptions(settings).sky, visualization::Sky::kPartiallyCloudy);
        dialog->close();
        QVERIFY(settings.contains(QStringLiteral("settings_window/size")));
    }

    static void LoadsAndSavesWarningOptions() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        visualization::WarningOptions stored;
        stored.invalid_asset_files = false;
        SaveWarningOptions(settings, stored);
        MainWindow window(std::make_shared<report::Reporter>(), &settings);

        window.ShowSettings();
        auto* dialog = window.findChild<SettingsDialog*>();
        QVERIFY(dialog->Warnings() == stored);
        for (auto* box : dialog->findChildren<QCheckBox*>()) {
            if (box->text() == QStringLiteral("Missing or corrupted OpenMATERIAL 3D material")) {
                box->setChecked(false);
            }
        }

        const visualization::WarningOptions saved = LoadWarningOptions(settings);
        QVERIFY(!saved.invalid_asset_files);
        QVERIFY(!saved.missing_open_material);
        QVERIFY(saved.invalid_material_files);
    }

    static void OffersOpenMaterialColoringsWhileATraceIsOpen() {
        const MainWindow window(std::make_shared<report::Reporter>());
        auto* panel = window.findChild<LightingPanel*>();
        QVERIFY(!panel->OpenMaterialColoringsAvailable());

        emit window.GetTraceSession()->TraceOpened(QStringLiteral("trace.osi"), 1);
        QVERIFY(panel->OpenMaterialColoringsAvailable());

        emit window.GetTraceSession()->OpenFailed();
        QVERIFY(!panel->OpenMaterialColoringsAvailable());
    }

    static void KeepsASavedOpenMaterialColoringUntilATraceIsOpened() {
        const QTemporaryDir directory;
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        visualization::LightingOptions stored;
        stored.scene_coloring = visualization::SceneColoring::kOpenMaterialExistence;
        SaveLightingOptions(settings, stored);
        const MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* panel = window.findChild<LightingPanel*>();

        for (auto* button : panel->findChildren<QRadioButton*>()) {
            if (button->text() == QStringLiteral("Directional light")) {
                button->setChecked(true);
            }
        }
        QCOMPARE(LoadLightingOptions(settings).scene_coloring, visualization::SceneColoring::kOpenMaterialExistence);

        emit window.GetTraceSession()->TraceOpened(QStringLiteral("trace.osi"), 1);
        QCOMPARE(panel->findChild<QComboBox*>()->currentText(), QStringLiteral("OpenMATERIAL 3D existence"));
    }

    static void TheFileMenuHasTheSystemEntriesThenTraceAndTcp() {
        const MainWindow window(std::make_shared<report::Reporter>());

        // New, Open, Open Recent, Save, Save As; then the trace and TCP entries.
        const auto actions = window.menuBar()->actions().at(0)->menu()->actions();
        QVERIFY(actions.size() > 9);
        QCOMPARE(actions.at(0)->text(), QStringLiteral("&New System"));
        QCOMPARE(actions.at(0)->shortcut(), QKeySequence(QKeySequence::New));
        QCOMPARE(actions.at(1)->text(), QStringLiteral("&Open..."));
        QCOMPARE(actions.at(1)->shortcut(), QKeySequence(QKeySequence::Open));
        QCOMPARE(actions.at(2)->text(), QStringLiteral("Open &Recent"));
        QVERIFY(actions.at(2)->menu() != nullptr);
        QVERIFY(!actions.at(2)->isEnabled());
        QCOMPARE(actions.at(3)->text(), QStringLiteral("&Save"));
        QCOMPARE(actions.at(3)->shortcut(), QKeySequence(QKeySequence::Save));
        QVERIFY(!actions.at(3)->isEnabled());  // no system yet
        QCOMPARE(actions.at(4)->text(), QStringLiteral("Save &As..."));
        QVERIFY(actions.at(5)->isSeparator());
        QCOMPARE(actions.at(6)->text(), QStringLiteral("Open OSI &Trace..."));
        QCOMPARE(actions.at(6)->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
        // The traces of the last live run, empty and disabled until a run wrote some.
        QCOMPARE(actions.at(7)->text(), QStringLiteral("Traces of the &Last Run"));
        QVERIFY(actions.at(7)->menu() != nullptr);
        QVERIFY(!actions.at(7)->isEnabled());
        QCOMPARE(actions.at(8)->text(), QStringLiteral("Set TCP &Connection..."));
        QCOMPARE(actions.at(8)->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_T));
    }

    static void TheMenusAreFileEditViewAndHelp() {
        const MainWindow window(std::make_shared<report::Reporter>());

        // The playback and simulation actions live on the playback bar and the Orchestration tab, not in menus.
        const auto menus = window.menuBar()->actions();
        QCOMPARE(menus.size(), 4);
        QCOMPARE(menus.at(0)->text(), QStringLiteral("&File"));
        QCOMPARE(menus.at(1)->text(), QStringLiteral("&Edit"));
        QCOMPARE(menus.at(2)->text(), QStringLiteral("&View"));
        QCOMPARE(menus.at(3)->text(), QStringLiteral("&Help"));
        // Edit: Undo, Redo, Delete, Rename and Select All, with standard shortcuts; disabled without a system.
        const auto edit = menus.at(1)->menu()->actions();
        QCOMPARE(edit.size(), 6);
        QCOMPARE(edit.at(0)->shortcut(), QKeySequence(QKeySequence::Undo));
        QVERIFY(!edit.at(0)->isEnabled());
        QCOMPARE(edit.at(3)->shortcut(), QKeySequence(QKeySequence::Delete));
        QCOMPARE(edit.at(4)->shortcut(), QKeySequence(Qt::Key_F2));
        QCOMPARE(edit.at(5)->shortcut(), QKeySequence(QKeySequence::SelectAll));
    }

    static void TheViewMenuReloadsThe3DModels() {
        auto reporter = std::make_shared<report::Reporter>();
        // Not shown: the offscreen platform cannot create the 3D view's OpenGL context, and Qt leaks the failed context.
        const MainWindow window(reporter);

        const auto view = window.menuBar()->actions().at(2)->menu()->actions();
        QCOMPARE(view.size(), 1);
        QAction* reload = view.at(0);
        QCOMPARE(reload->objectName(), QStringLiteral("reload_models"));
        QCOMPARE(reload->text(), QStringLiteral("&Reload 3D Models"));
        QVERIFY(reload->isEnabled());
        QVERIFY(reload->shortcut().isEmpty());

        // Works without anything shown, and again; the models are loaded again on demand.
        reload->trigger();
        reload->trigger();
        QCoreApplication::processEvents();
    }

    static void TheLeftMenuKeepsItsWidthAndAlignsItsFields() {
        // One width whatever the menu shows; check boxes and combo boxes in one column, combo boxes alike.
        MainWindow window(std::make_shared<report::Reporter>());
        window.resize(1600, 1000);
        // Only the menu is laid out; the 3D view stays hidden, so that no OpenGL context is made.
        window.GetSceneView()->hide();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* area = window.findChild<MenuScrollArea*>();
        QVERIFY(area != nullptr);
        const int width = area->width();

        // A live run with two streams, a long stream name, sensors of both streams, cameras and detected objects.
        const std::string long_stream(120, 'x');
        window.findChild<StreamsPanel*>()->SetStreams({data::StreamInfo {1, "esmini.OSMPSensorViewOut", osi::OsiMessageType::kSensorView, "esmini", true},
                                                       data::StreamInfo {2, long_stream, osi::OsiMessageType::kSensorData, long_stream, true}},
                                                      1);
        auto* sensors = window.findChild<SensorsPanel*>();
        sensors->Reset(true);
        sensors->ShowSensors({visualization::PointCloudId {visualization::PointCloudKind::kLidarDetection, 0, long_stream},
                              visualization::PointCloudId {visualization::PointCloudKind::kRadarDetection, 3, long_stream}},
                             false);
        window.findChild<CamerasPanel*>()->ShowCameras(long_stream, {5});
        window.findChild<DetectedObjectsPanel*>()->ShowDetectedObjects({true, true});
        for (auto* section : area->widget()->findChildren<CollapsibleSection*>()) {
            section->SetExpanded(true);
        }
        window.findChild<ViewOptionsPanel*>()->SetSettings(scene::CameraSettings {scene::CameraMode::kTrackObject});
        visualization::LightingOptions lighting;
        lighting.mode = visualization::LightingMode::kDirectionalLight;
        window.findChild<LightingPanel*>()->SetOptions(lighting);
        QApplication::processEvents();
        QTest::qWait(50);

        QCOMPARE(area->width(), width);
        QVERIFY2(area->widget()->minimumSizeHint().width() <= area->viewport()->width(),
                 qPrintable(QStringLiteral("%1 > %2").arg(area->widget()->minimumSizeHint().width()).arg(area->viewport()->width())));
        QCOMPARE(area->widget()->width(), area->viewport()->width());
        const auto left_of = [area](const QWidget* widget) { return widget->mapTo(area->widget(), QPoint(0, 0)).x(); };
        std::set<int> check_box_columns;
        for (const auto* box : area->widget()->findChildren<QCheckBox*>()) {
            if (box->isVisible()) {
                check_box_columns.insert(left_of(box));
            }
        }
        QCOMPARE(check_box_columns.size(), std::size_t {1});
        std::set<std::pair<int, int>> combo_geometries;
        for (const auto* box : area->widget()->findChildren<QComboBox*>()) {
            if (box->isVisible()) {
                combo_geometries.insert({left_of(box), box->width()});
            }
        }
        QCOMPARE(combo_geometries.size(), std::size_t {1});
        QCOMPARE(combo_geometries.begin()->first, *check_box_columns.begin());
        // No fixed text of a check box or radio button is cut off; only names (stream names, titles) are elided.
        for (const auto* button : area->widget()->findChildren<QAbstractButton*>()) {
            if (button->isVisible() && !sidebar_form::IsElided(*button)) {
                QVERIFY2(button->width() >= button->sizeHint().width(),
                         qPrintable(QStringLiteral("\"%1\": %2 < %3").arg(button->text()).arg(button->width()).arg(button->sizeHint().width())));
            }
        }
    }

    static void RunAndStopWorkInTheWholeWindowWithoutAMenu() {
        // Run (F5) and Stop (Shift+F5) are actions of the window, so their keys work in both tabs.
        const MainWindow window(std::make_shared<report::Reporter>());
        const OrchestrationTab* tab = window.GetOrchestrationTab();
        QVERIFY(window.actions().contains(tab->RunAction()));
        QVERIFY(window.actions().contains(tab->StopAction()));
        QCOMPARE(tab->RunAction()->shortcut(), QKeySequence(Qt::Key_F5));
        QCOMPARE(tab->StopAction()->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_F5));
        QCOMPARE(tab->RunAction()->shortcutContext(), Qt::WindowShortcut);
        QVERIFY(!tab->RunAction()->isEnabled());
        // Check Configuration and the recording actions belong to the Orchestration tab.
        QCOMPARE(tab->CheckConfigurationAction()->text(), QStringLiteral("Check &Configuration"));
        QVERIFY(tab->actions().contains(tab->RecordOutputAction()));
        QVERIFY(tab->actions().contains(tab->RecordAllAction()));
        QCOMPARE(tab->RecordOutputAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_R));
        QCOMPARE(tab->RecordAllAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
        QVERIFY(!tab->RecordOutputAction()->isEnabled());
        // The playback keys belong to the 3D view and the playback bar.
        const auto* bar = window.findChild<PlaybackBar*>();
        for (QAction* action : bar->Actions()) {
            QVERIFY(window.GetSceneView()->parentWidget()->actions().contains(action));
            QCOMPARE(action->shortcutContext(), Qt::WidgetWithChildrenShortcut);
        }
    }

    static void TheHelpMenuHasTheDocumentationTheExamplesTheProblemHelpAndAbout() {
        const MainWindow window(std::make_shared<report::Reporter>());

        const auto actions = HelpMenuActions(window);
        const QStringList expected {QStringLiteral("open_quick_start"),   QStringLiteral("open_user_manual"),         QString(),
                                    QStringLiteral("show_shortcuts"),     QStringLiteral("open_shortcuts_reference"), QString(),
                                    QStringLiteral("open_example_trace"), QStringLiteral("example_systems_menu"),     QString(),
                                    QStringLiteral("report_problem"),     QStringLiteral("open_log_folder"),          QString(),
                                    QStringLiteral("show_about")};
        QCOMPARE(actions.size(), expected.size());
        for (int i = 0; i < actions.size(); ++i) {
            if (expected.at(i).isEmpty()) {
                QVERIFY2(actions.at(i)->isSeparator(), qPrintable(QString::number(i)));
            } else if (actions.at(i)->menu() != nullptr) {
                QCOMPARE(actions.at(i)->menu()->objectName(), expected.at(i));  // the example systems (tests/gui/example_systems_test.cpp)
            } else {
                QCOMPARE(actions.at(i)->objectName(), expected.at(i));
            }
        }
        QCOMPARE(actions.at(0)->text(), QStringLiteral("&Quick Start"));
        QCOMPARE(actions.at(1)->text(), QStringLiteral("User &Manual"));
        QCOMPARE(actions.at(1)->shortcut(), QKeySequence(QKeySequence::HelpContents));
        QCOMPARE(actions.at(3)->text(), QStringLiteral("&Keyboard Shortcuts"));
        QCOMPARE(actions.at(4)->text(), QStringLiteral("Keyboard Shortcuts (&Online)"));
        QCOMPARE(actions.at(6)->text(), QStringLiteral("Open &Example Trace"));
        QCOMPARE(actions.at(9)->text(), QStringLiteral("Report a &Problem"));
        QCOMPARE(actions.at(10)->text(), QStringLiteral("Open &Log Folder"));
        QCOMPARE(actions.at(12)->text(), QStringLiteral("&About Vecosim"));
        QCOMPARE(actions.at(12)->menuRole(), QAction::AboutRole);
    }

    static void TheHelpMenuOpensTheOnlineDocumentationOfThisVersion() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        QList<QUrl> opened;
        window.SetUrlOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        // The scheme of the documentation website: one folder per release X.Y, "dev" for development builds.
        const QString version = QString::fromStdString(about::DocumentationVersion(kVersion, kReleaseBuild));
        const QString base = QStringLiteral("https://persival-gmbh.github.io/Vecosim/vecosim/") + version + QLatin1Char('/');
        const std::vector<std::pair<QString, QString>> pages {
            {QStringLiteral("open_quick_start"), base + QStringLiteral("first-run.html")},
            {QStringLiteral("open_user_manual"), base + QStringLiteral("index.html")},
            {QStringLiteral("open_shortcuts_reference"), base + QStringLiteral("keyboard-shortcuts.html")},
            {QStringLiteral("report_problem"), QStringLiteral("https://github.com/Persival-GmbH/Vecosim/issues/new/choose")},
        };

        for (const auto& [name, url] : pages) {
            auto* action = window.findChild<QAction*>(name);
            QVERIFY2(action != nullptr, qPrintable(name));
            QCOMPARE(action->statusTip(), url);
            action->trigger();
            QCOMPARE(opened.size(), 1);
            QCOMPARE(opened.takeFirst(), QUrl(url));
        }
        QVERIFY(sink->Reports().empty());
        QVERIFY(version == QStringLiteral("dev") || (kReleaseBuild && QString::fromLatin1(kVersion).startsWith(version + QLatin1Char('.'))));
    }

    static void OpenWebPageReportsABrowserThatCannotBeStarted() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        window.SetUrlOpener([](const QUrl& /*url*/) { return false; });

        window.findChild<QAction*>(QStringLiteral("open_user_manual"))->trigger();

        QCOMPARE(sink->Reports().size(), std::size_t {1});
        const auto& report = sink->Reports().front();
        QCOMPARE(report.severity, report::Severity::kWarning);
        QCOMPARE(QString::fromStdString(report.source), QString::fromStdString(about::DocumentationUrl(about::DocumentationPage::kUserManual)));
        QVERIFY(report.hint.find(report.source) != std::string::npos);  // the address to open by hand
    }

    static void OpenLogFolderCreatesAndOpensTheFolder() {
        const test::TempDirectory directory;
        const auto log_directory = directory.Path() / "state" / "vecosim" / "logs";
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        QList<QUrl> opened;
        window.SetUrlOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        window.SetLogDirectory(log_directory);

        window.findChild<QAction*>(QStringLiteral("open_log_folder"))->trigger();

        QVERIFY(std::filesystem::is_directory(log_directory));
        QCOMPARE(opened.size(), 1);
        QCOMPARE(opened.first(), QUrl::fromLocalFile(QString::fromStdString(log_directory.u8string())));
        QVERIFY(sink->Reports().empty());
    }

    static void OpenLogFolderReportsProblems() {
        const test::TempDirectory directory;
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        window.SetUrlOpener([](const QUrl& /*url*/) { return false; });

        window.OpenLogFolder();  // no log folder known
        window.SetLogDirectory(directory.Path());
        window.OpenLogFolder();  // the file manager fails
        const auto file = directory.Path() / "file";
        test::WriteTraceFile(file, {});
        window.SetLogDirectory(file / "logs");
        window.OpenLogFolder();  // the folder cannot be created

        QCOMPARE(sink->Reports().size(), std::size_t {3});
        QCOMPARE(sink->Reports().at(0).severity, report::Severity::kWarning);
        QCOMPARE(sink->Reports().at(1).severity, report::Severity::kWarning);
        QCOMPARE(sink->Reports().at(1).source, directory.Path().u8string());
        QCOMPARE(sink->Reports().at(2).severity, report::Severity::kError);
        for (const auto& report : sink->Reports()) {
            QVERIFY(!report.hint.empty());
        }
    }

    static void OpenExampleTraceOpensTheExampleTrace() {
        const test::TempDirectory directory;
        const auto trace = directory.Path() / "example_sd_.osi";
        test::WriteTraceFile(trace, {SerializedSensorDataWithHost(1, 10.0)});
        MainWindow window(std::make_shared<report::Reporter>());
        window.SetExampleTrace(trace);
        QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.findChild<QAction*>(QStringLiteral("open_example_trace"))->trigger();

        QVERIFY(opened.wait(kWaitMilliseconds));
        QCOMPARE(opened.first().at(0).toString(), QStringLiteral("example_sd_.osi"));
    }

    static void OpenExampleTraceReportsAMissingExample() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);

        window.OpenExampleTrace();

        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QCOMPARE(sink->Reports().front().severity, report::Severity::kWarning);
    }

    static void OpensOneAboutDialog() {
        MainWindow window(std::make_shared<report::Reporter>());

        window.findChild<QAction*>(QStringLiteral("show_about"))->trigger();
        window.ShowAbout();

        const auto dialogs = window.findChildren<AboutDialog*>();
        QCOMPARE(dialogs.size(), 1);
        QVERIFY(dialogs.first()->isVisible());
        dialogs.first()->close();
    }

    static void HidesThePlaybackBarWhileConnected() {
        MainWindow window(std::make_shared<report::Reporter>());
        auto* bar = window.findChild<PlaybackBar*>();
        auto* panel = window.findChild<LightingPanel*>();

        window.ConnectTcp({"127.0.0.1", 3459, osi::OsiMessageType::kSensorData, net::MessagePattern::kPushPull});

        QVERIFY(window.GetTcpSession()->IsActive());
        QVERIFY(bar->isHidden());
        QVERIFY(panel->OpenMaterialColoringsAvailable());
        QCOMPARE(window.windowTitle(), QStringLiteral("tcp://127.0.0.1:3459 - Vecosim"));

        window.DisconnectTcp();

        QVERIFY(!window.GetTcpSession()->IsActive());
        QVERIFY(!bar->isHidden());
        QCOMPARE(window.windowTitle(), QStringLiteral("Vecosim"));
        QCOMPARE(window.statusBar()->currentMessage(), QStringLiteral("TCP disconnected"));
    }

    static void RequestsTheNextTcpFrameAtOnceWhileTheViewIsHidden() {
        test::ZmqTestSender sender(zmq::socket_type::rep);
        MainWindow window(std::make_shared<report::Reporter>());
        QSignalSpy frames(window.GetTcpSession(), &TcpSession::FrameChanged);
        window.ConnectTcp({"127.0.0.1", sender.Port(), osi::OsiMessageType::kSensorData, net::MessagePattern::kClientServer});

        QCOMPARE(sender.Receive(std::chrono::milliseconds(5000)), std::optional<std::string>("ready"));
        sender.Send(test::SerializedSensorData(1, 1));
        QVERIFY(frames.wait(5000));

        // The hidden window draws nothing, so the frame is acknowledged without waiting for its rendering.
        QCOMPARE(sender.Receive(std::chrono::milliseconds(5000)), std::optional<std::string>("ready"));
    }

    static void TheViewShowsWhileTheTraceFileLoads() {
        const test::TempDirectory directory;
        const auto path = directory.Path() / "trace_sd_.osi";
        test::WriteTraceFile(path, {SerializedSensorDataWithHost(1, 10.0)});
        MainWindow window(std::make_shared<report::Reporter>());
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(path.string()), osi::OsiMessageType::kSensorData);

        QVERIFY(window.GetSceneView()->IsTraceFileLoading());
        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(!window.GetSceneView()->IsTraceFileLoading());
    }

    static void ConnectingOverTcpDoesNotShowTheTraceFileLoading() {
        const test::TempDirectory directory;
        const auto path = directory.Path() / "trace_sd_.osi";
        test::WriteTraceFile(path, {SerializedSensorDataWithHost(1, 10.0)});
        MainWindow window(std::make_shared<report::Reporter>());
        window.OpenTrace(QString::fromStdString(path.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(window.GetSceneView()->IsTraceFileLoading());

        window.ConnectTcp({"127.0.0.1", 3459, osi::OsiMessageType::kSensorData, net::MessagePattern::kPushPull});

        QVERIFY(!window.GetSceneView()->IsTraceFileLoading());
        window.DisconnectTcp();
    }

    static void RefusesTracesOfMessagesItCannotDisplay() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        const QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.OpenTrace(QStringLiteral("20261113T101500Z_tu_380_32112_5_traffic.osi"));

        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QCOMPARE(sink->Reports().at(0).severity, report::Severity::kError);
        QVERIFY(!sink->Reports().at(0).hint.empty());
        QCOMPARE(opened.count(), 0);
    }

    static void AnMcapTraceWithSeveralChannelsAsksWhichOneToShow() {
        // The fixture has a SensorView and a GroundTruth channel, compressed with zstd.
        const QString path = QStringLiteral(VECOSIM_SOURCE_DIR "/tests/data/mcap/sv_gt_zstd.mcap");
        MainWindow window(std::make_shared<report::Reporter>());
        QStringList offered;
        window.SetItemChooser([&offered](const QString&, const QString&, const QStringList& items, int) {
            offered = items;
            return items.value(1);
        });
        const QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(path);

        QCOMPARE(offered, (QStringList {QStringLiteral("Esmini.OSMPSensorViewOut (SensorView)"), QStringLiteral("Esmini.OSMPGroundTruth (GroundTruth)")}));
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(1).toInt(), 2);  // the GroundTruth channel has two messages
    }

    static void CancellingTheChannelChoiceOpensNothing() {
        const QString path = QStringLiteral(VECOSIM_SOURCE_DIR "/tests/data/mcap/sv_gt_zstd.mcap");
        MainWindow window(std::make_shared<report::Reporter>());
        window.SetItemChooser([](const QString&, const QString&, const QStringList&, int) { return QString(); });
        const QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.OpenTrace(path);
        QTest::qWait(100);

        QCOMPARE(opened.count(), 0);
    }

    static void AnMcapTraceWithOneChannelOpensWithoutQuestion() {
        const QString path = QStringLiteral(VECOSIM_SOURCE_DIR "/tests/data/mcap/sv_lz4.mcap");
        MainWindow window(std::make_shared<report::Reporter>());
        int questions = 0;
        window.SetItemChooser([&questions](const QString&, const QString&, const QStringList&, int) {
            ++questions;
            return QString();
        });
        QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.OpenTrace(path);

        QVERIFY(opened.wait(kWaitMilliseconds));
        QCOMPARE(questions, 0);
        QCOMPARE(opened.at(0).at(1).toInt(), 5);
    }

    // The file manager recognizes an MCAP file by its first bytes and offers it to Vecosim without the extension.
    static void AnMcapTraceWithoutExtensionOpensAsMultiChannelTrace() {
        const QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("recording"));
        QVERIFY(QFile::copy(QStringLiteral(VECOSIM_SOURCE_DIR "/tests/data/mcap/sv_lz4.mcap"), path));
        MainWindow window(std::make_shared<report::Reporter>());
        int questions = 0;
        window.SetItemChooser([&questions](const QString&, const QString&, const QStringList&, int) {
            ++questions;
            return QString();
        });
        QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.OpenTrace(path);

        QVERIFY(opened.wait(kWaitMilliseconds));
        QCOMPARE(questions, 0);  // no question for the message type
        QCOMPARE(opened.at(0).at(1).toInt(), 5);
    }

    static void AnUnreadableMcapFileIsReported() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        const QSignalSpy opened(window.GetTraceSession(), &TraceSession::TraceOpened);

        window.OpenTrace(QStringLiteral("missing.mcap"));

        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QCOMPARE(sink->Reports().at(0).severity, report::Severity::kError);
        QCOMPARE(sink->Reports().at(0).source, std::string("missing.mcap"));
        QCOMPARE(opened.count(), 0);
    }

    static void OpeningATraceClosesTheTcpConnection() {
        MainWindow window(std::make_shared<report::Reporter>());
        window.ConnectTcp({});

        window.OpenTrace(QStringLiteral("missing_sd_.osi"), osi::OsiMessageType::kSensorData);

        QVERIFY(!window.GetTcpSession()->IsActive());
        QVERIFY(!window.findChild<PlaybackBar*>()->isHidden());
    }

    static void TheVisualizationTabComesFirstAndTracesSelectIt() {
        // Two tabs; a trace selects Visualization.
        MainWindow window(std::make_shared<report::Reporter>());
        auto* tabs = window.findChild<QTabWidget*>(QStringLiteral("main_tabs"));
        QVERIFY(tabs != nullptr);
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(tabs->tabText(0), QStringLiteral("Orchestration"));
        QCOMPARE(tabs->tabText(1), QStringLiteral("Visualization"));
        QVERIFY(!window.ShowsOrchestration());

        tabs->setCurrentIndex(0);
        window.OpenTrace(QStringLiteral("missing_sd_.osi"), osi::OsiMessageType::kSensorData);

        QVERIFY(!window.ShowsOrchestration());
    }

    static void OpeningASystemShowsItInTheOrchestrationTabWithoutAnEngine() {
        // Open shows the system; the engine starts only with Run. The status bar summarizes its problems.
        const test::TempDirectory folder;
        const std::filesystem::path ssd = CopyFixture(folder.Path());
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);

        QVERIFY(window.OpenSystem(QString::fromStdString(ssd.u8string())));

        QVERIFY(window.ShowsOrchestration());
        QCOMPARE(window.windowTitle(), QStringLiteral("three_nodes.ssd[*] - Vecosim"));
        QVERIFY(!window.isWindowModified());
        QVERIFY(!window.GetLiveSession()->IsOpen());
        QVERIFY(window.GetOrchestrationTab()->HasSystem());
        auto* status = window.findChild<QLabel*>(QStringLiteral("system_status"));
        QVERIFY(status != nullptr);
        QVERIFY(QTest::qWaitFor([&] { return window.GetOrchestrationTab()->InterfacesComplete(); }, kWaitMilliseconds));
        // The FMUs are missing: two Errors, shown on the canvas and summarized, not pushed into the reporter.
        QCOMPARE(status->text(), QStringLiteral("three_nodes.ssd - 2 errors, 0 warnings"));
        QVERIFY(!status->isHidden());
        QVERIFY(sink->Reports().empty());
    }

    static void RunRefusesASystemWithErrorsAndReportsThem() {
        // Run does not start the engine for a system with Errors; they go to the error dialog.
        const test::TempDirectory folder;
        const std::filesystem::path ssd = CopyFixture(folder.Path());
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        QVERIFY(window.OpenSystem(QString::fromStdString(ssd.u8string())));
        QVERIFY(QTest::qWaitFor([&] { return window.GetOrchestrationTab()->InterfacesComplete(); }, kWaitMilliseconds));

        QVERIFY(!window.RunSystem());

        QVERIFY(window.ShowsOrchestration());
        QVERIFY(!window.GetLiveSession()->IsOpen());
        QCOMPARE(sink->Reports().size(), std::size_t {2});
        QCOMPARE(sink->Reports().at(0).severity, report::Severity::kError);
        QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("cannot be run")));
    }

    static void RunRightAfterOpeningWaitsForTheFmusAndThenRefusesErrors() {
        // The FMUs' Errors are known only once their interfaces are read; Run waits for them (e.g. vecosim --run).
        const test::TempDirectory folder;
        const std::filesystem::path ssd = CopyFixture(folder.Path());
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        MainWindow window(reporter);
        QVERIFY(window.OpenSystem(QString::fromStdString(ssd.u8string())));

        window.RunSystem();

        QVERIFY(QTest::qWaitFor([&] { return sink->Reports().size() == 2; }, kWaitMilliseconds));
        QVERIFY(!window.GetLiveSession()->IsOpen());
        QVERIFY(window.ShowsOrchestration());
    }

    static void AFileThatCannotBeOpenedKeepsTheOpenSystem() {
        const test::TempDirectory folder;
        const std::filesystem::path ssd = CopyFixture(folder.Path());
        MainWindow window(std::make_shared<report::Reporter>());
        QVERIFY(window.OpenSystem(QString::fromStdString(ssd.u8string())));

        QVERIFY(!window.OpenSystem(QString::fromStdString((folder.Path() / "missing.ssd").u8string())));

        QVERIFY(window.GetOrchestrationTab()->SystemPath().endsWith(QStringLiteral("three_nodes.ssd")));
    }

    static void OpeningASystemKeepsTheTcpConnectionWithoutAsking() {
        // Opening only shows the system; running it ends the connection (after asking).
        const test::TempDirectory folder;
        const std::filesystem::path ssd = CopyFixture(folder.Path());
        MainWindow window(std::make_shared<report::Reporter>());
        int questions = 0;
        window.SetConfirmer([&questions](const QString& /*title*/, const QString& /*question*/) {
            ++questions;
            return false;
        });
        window.ConnectTcp({});

        QVERIFY(window.OpenSystem(QString::fromStdString(ssd.u8string())));

        QCOMPARE(questions, 0);
        QVERIFY(window.ShowsOrchestration());
        QVERIFY(window.GetTcpSession()->IsActive());
        window.DisconnectTcp();
    }

    static void AcceptsDroppedTraceFilesOnly() {
        const MainWindow window(std::make_shared<report::Reporter>());

        QVERIFY(window.acceptDrops());
    }

    static void AcceptsDroppedTracesAndSystems() {
        // Traces (.osi) and systems (.ssd) can be dropped, nothing else.
        MainWindow window(std::make_shared<report::Reporter>());
        const auto accepts = [&window](const QString& file) {
            QMimeData mime_data;
            mime_data.setUrls({QUrl::fromLocalFile(file)});
            QDragEnterEvent event(QPoint(1, 1), Qt::CopyAction, &mime_data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&window, &event);
            return event.isAccepted();
        };

        QVERIFY(accepts(QStringLiteral("/data/trace_sd.osi")));
        QVERIFY(accepts(QStringLiteral("/data/drive.MCAP")));
        QVERIFY(accepts(QStringLiteral("/data/system.SSD")));
        QVERIFY(!accepts(QStringLiteral("/data/notes.txt")));
    }

    static void ListsTheSensorsOfTheFramesAndSavesTheirStyles() {
        const test::TempDirectory directory;
        const auto trace = directory.Path() / "sensors_sd_.osi";
        test::WriteTraceFile(trace, {SerializedSensorDataWithLidars(1, {2}), SerializedSensorDataWithLidars(2, {2, 5})});
        const QTemporaryDir settings_directory;
        QSettings settings(settings_directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* panel = window.findChild<SensorsPanel*>();
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {1});

        // A sensor that appears in a later frame gets its section then.
        window.GetTraceSession()->Next();
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {2});
        QCOMPARE(panel->Sections().at(1)->Title(), QStringLiteral("Lidar detection 5"));

        panel->Sections().at(1)->SetSolidColor(QColor(0, 255, 0));
        const visualization::PointCloudId id {visualization::PointCloudKind::kLidarDetection, 5};
        QCOMPARE(LoadPointCloudStyle(settings, id).color, glm::vec3(0.0F, 1.0F, 0.0F));

        // The sensors of the first frame are listed again for another trace.
        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {1});
    }

    static void SensorSectionsFollowTheGroundTruthElements() {
        const MainWindow window(std::make_shared<report::Reporter>());
        const auto* elements = window.findChild<VisualizingElementsPanel*>();
        const auto* detected_objects = window.findChild<DetectedObjectsPanel*>();
        const auto* sensors = window.findChild<SensorsPanel*>();

        const QLayout* menu = elements->parentWidget()->layout();
        QVERIFY(menu->indexOf(elements) < menu->indexOf(detected_objects));
        QVERIFY(menu->indexOf(detected_objects) < menu->indexOf(sensors));
    }

    static void ShowsTheDetectedObjectSectionsOfTheFramesAndSavesTheirStyles() {
        const test::TempDirectory directory;
        const auto trace = directory.Path() / "detected_objects_sd_.osi";
        test::WriteTraceFile(trace, {SerializedSensorDataWithDetectedObjects(1, 0), SerializedSensorDataWithDetectedObjects(2, 2)});
        const QTemporaryDir settings_directory;
        QSettings settings(settings_directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        MainWindow window(std::make_shared<report::Reporter>(), &settings);
        auto* panel = window.findChild<DetectedObjectsPanel*>();
        DetectedObjectSection* moving = panel->Section(visualization::DetectedObjectKind::kMoving);
        DetectedObjectSection* stationary = panel->Section(visualization::DetectedObjectKind::kStationary);
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(moving->isHidden());
        const auto* sensors = window.findChild<SensorsPanel*>();
        QVERIFY(sensors->IsNoSensorMessageShown());  // no sensor output at all

        window.GetTraceSession()->Next();
        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(!moving->isHidden());
        QVERIFY(stationary->isHidden());
        QVERIFY(!sensors->IsNoSensorMessageShown());  // detected objects are sensor output

        moving->SetColor(QColor(0, 0, 255));
        QCOMPARE(LoadDetectedObjectOptions(settings).moving.color, glm::vec3(0.0F, 0.0F, 1.0F));

        // Another trace starts without sections until its frames have detected objects.
        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(moving->isHidden());

        // The saved style is loaded with the next window.
        const MainWindow next(std::make_shared<report::Reporter>(), &settings);
        QCOMPARE(next.findChild<DetectedObjectsPanel*>()->Options().moving.color, glm::vec3(0.0F, 0.0F, 1.0F));
    }

    static void ShowingACameraImageOpensTheCameraImageWindow() {
        const test::TempDirectory directory;
        const auto trace = directory.Path() / "cameras_sd_.osi";
        test::WriteTraceFile(trace, {SerializedSensorDataWithCameras(1, {2}), SerializedSensorDataWithCameras(2, {2, 7})});
        MainWindow window(std::make_shared<report::Reporter>());
        auto* panel = window.findChild<CamerasPanel*>();
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {1});
        QVERIFY(window.findChild<CameraImageWindow*>() == nullptr);
        QVERIFY(!window.findChild<SensorsPanel*>()->IsNoSensorMessageShown());  // cameras are sensor output

        // Checking "Show image" opens the window with the image of the current frame.
        panel->Sections().at(0)->findChild<QCheckBox*>()->setChecked(true);
        auto* camera_window = window.findChild<CameraImageWindow*>();
        QVERIFY(camera_window != nullptr);
        QVERIFY(camera_window->isVisible());
        QCOMPARE(camera_window->ListedCameras(), (std::vector<std::uint64_t> {2}));
        QCOMPARE(camera_window->ShownImage().pixelColor(0, 0), QColor(1, 1, 1));

        // The window follows the frames; a camera that appears later gets its section.
        window.GetTraceSession()->Next();
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {2});
        QCOMPARE(camera_window->ShownImage().pixelColor(0, 0), QColor(2, 2, 2));
        panel->Sections().at(1)->findChild<QCheckBox*>()->setChecked(true);
        QCOMPARE(camera_window->ListedCameras(), (std::vector<std::uint64_t> {2, 7}));

        // Closing the window hides all images; showing one again reopens it.
        camera_window->close();
        QVERIFY(panel->ShownCameras().empty());
        panel->Sections().at(1)->findChild<QCheckBox*>()->setChecked(true);
        QVERIFY(camera_window->isVisible());
        QCOMPARE(camera_window->ListedCameras(), (std::vector<std::uint64_t> {7}));

        // Hiding the last image closes the window.
        panel->Sections().at(1)->findChild<QCheckBox*>()->setChecked(false);
        QVERIFY(camera_window->isHidden());

        // Another trace starts without camera sections and with the window closed.
        panel->Sections().at(0)->findChild<QCheckBox*>()->setChecked(true);
        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(camera_window->isHidden());
        QVERIFY(camera_window->ListedCameras().empty());
        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(panel->Sections().size(), std::size_t {1});
        QVERIFY(!panel->Sections().at(0)->IsImageShown());
    }

    static void CameraSectionsFollowTheSensorSections() {
        const MainWindow window(std::make_shared<report::Reporter>());
        const auto* sensors = window.findChild<SensorsPanel*>();
        const auto* cameras = window.findChild<CamerasPanel*>();

        const QLayout* menu = sensors->parentWidget()->layout();
        QVERIFY(menu->indexOf(sensors) < menu->indexOf(cameras));
    }

    static void FindsTheHostVehicleNamedOnlyByTheSensorView() {
        const test::TempDirectory directory;
        const auto trace = directory.Path() / "sensor_view_host_sd_.osi";
        test::WriteTraceFile(trace, {SerializedSensorDataWithSensorViewHost(30.0)});
        MainWindow window(std::make_shared<report::Reporter>());
        auto* combo = window.findChild<ViewOptionsPanel*>()->findChild<QComboBox*>();
        QSignalSpy frames(window.GetTraceSession(), &TraceSession::FrameChanged);

        window.OpenTrace(QString::fromStdString(trace.string()), osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));

        QCOMPARE(combo->currentText(), QStringLiteral("0 (host)"));
        QCOMPARE(window.GetSceneView()->TrackedObject(), std::optional<std::uint64_t>(0));
        const scene::Camera expected = scene::DefaultObjectCamera(scene::TargetPose {{30.0F, 0.0F, 0.0F}, glm::mat3(1.0F), glm::vec3(0.0F)});
        QVERIFY(glm::length(window.GetSceneView()->GetCamera().Eye() - expected.Eye()) < 1e-3F);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::MainWindowTest)
#include "main_window_test.moc"
