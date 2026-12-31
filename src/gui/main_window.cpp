// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/main_window.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <QAction>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include "about/online_help.h"
#include "compression/mcap_decompression.h"
#include "cosim/cosim_error.h"
#include "editor/example_copy.h"
#include "editor/system_editor.h"
#include "gui/about_dialog.h"
#include "gui/camera_image_window.h"
#include "gui/cameras_panel.h"
#include "gui/detected_objects_panel.h"
#include "gui/example_systems_menu.h"
#include "gui/lighting_panel.h"
#include "gui/live_session.h"
#include "gui/menu_scroll_area.h"
#include "gui/orchestration_tab.h"
#include "gui/playback_bar.h"
#include "gui/scene_view.h"
#include "gui/sensors_panel.h"
#include "gui/settings_dialog.h"
#include "gui/settings_store.h"
#include "gui/shortcuts_dialog.h"
#include "gui/streams_panel.h"
#include "gui/tcp_connection_dialog.h"
#include "gui/tcp_session.h"
#include "gui/trace_session.h"
#include "gui/view_options_panel.h"
#include "gui/visualizing_elements_panel.h"
#include "osi/mcap_file.h"
#include "osi/mcap_trace_reader.h"
#include "osi/osi_normalization.h"
#include "osi/trace_file_name.h"
#include "report/report.h"
#include "visualization/camera_image.h"
#include "visualization/detected_objects.h"
#include "visualization/sensor_point_clouds.h"

namespace vecosim::gui {

namespace {

/// Shows the wait cursor while it lives.
class WaitCursor {
   public:
    WaitCursor() { QGuiApplication::setOverrideCursor(Qt::WaitCursor); }

    ~WaitCursor() { QGuiApplication::restoreOverrideCursor(); }

    WaitCursor(const WaitCursor&) = delete;
    WaitCursor& operator=(const WaitCursor&) = delete;
    WaitCursor(WaitCursor&&) = delete;
    WaitCursor& operator=(WaitCursor&&) = delete;
};

constexpr int kDefaultWidth = 1280;
constexpr int kDefaultHeight = 800;
const QString kSettingsWindowSize = QStringLiteral("settings_window/size");
constexpr std::array kMessageTypes {osi::OsiMessageType::kGroundTruth, osi::OsiMessageType::kSensorView, osi::OsiMessageType::kSensorData};

// The trace (.osi or .mcap) or system (.ssd) of a drop; empty for anything else.
QString DroppedFile(const QMimeData* mime_data) {
    if (mime_data == nullptr || !mime_data->hasUrls() || mime_data->urls().size() != 1) {
        return {};
    }
    const QString path = mime_data->urls().constFirst().toLocalFile();
    return path.endsWith(QStringLiteral(".osi"), Qt::CaseInsensitive) || path.endsWith(QStringLiteral(".mcap"), Qt::CaseInsensitive) ||
                   path.endsWith(QStringLiteral(".ssd"), Qt::CaseInsensitive)
               ? path
               : QString();
}

bool IsSystemFile(const QString& path) { return path.endsWith(QStringLiteral(".ssd"), Qt::CaseInsensitive); }

// A run is active from the start of the engine until it has ended; meanwhile the system cannot be changed.
bool IsRunActive(const link::RunState state) {
    switch (state) {
        case link::RunState::kStarting:
        case link::RunState::kLoading:
        case link::RunState::kPreparing:
        case link::RunState::kReady:
        case link::RunState::kRunning:
        case link::RunState::kPaused:
        case link::RunState::kStopping:
            return true;
        case link::RunState::kNone:
        case link::RunState::kFinished:
        case link::RunState::kFailed:
        case link::RunState::kCrashed:
            break;
    }
    return false;
}

}  // namespace

MainWindow::MainWindow(std::shared_ptr<report::Reporter> reporter, QSettings* settings, QWidget* parent)
    : QMainWindow(parent),
      reporter_(std::move(reporter)),
      settings_(settings),
      session_(new TraceSession(reporter_, this)),
      tcp_session_(new TcpSession(reporter_, this)),
      live_session_(new LiveSession(reporter_, this)),
      scene_view_(new SceneView(reporter_, this)),
      playback_bar_(new PlaybackBar(this)),
      view_options_panel_(new ViewOptionsPanel(this)),
      lighting_panel_(new LightingPanel(this)),
      visualizing_elements_panel_(new VisualizingElementsPanel(this)),
      detected_objects_panel_(new DetectedObjectsPanel(this)),
      sensors_panel_(new SensorsPanel(this)),
      cameras_panel_(new CamerasPanel(this)),
      streams_panel_(new StreamsPanel(this)),
      orchestration_(new OrchestrationTab(reporter_, this)),
      tabs_(new QTabWidget(this)),
      url_opener_([](const QUrl& url) { return QDesktopServices::openUrl(url); }),
      confirmer_([this](const QString& title, const QString& question) {
          return QMessageBox::warning(this, title, question, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Yes) == QMessageBox::Yes;
      }),
      save_prompter_([this](const QString& title, const QString& question) {
          // Native button order: the platform decides where Save, Discard and Cancel are.
          switch (QMessageBox::warning(this, title, question, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save)) {
              case QMessageBox::Save:
                  return SaveChoice::kSave;
              case QMessageBox::Discard:
                  return SaveChoice::kDiscard;
              default:
                  return SaveChoice::kCancel;
          }
      }),
      save_file_chooser_([this](const QString& caption, const QString& suggested) { return QFileDialog::getSaveFileName(this, caption, suggested, tr("Systems (*.ssd)")); }),
      example_copy_root_(std::filesystem::u8path(QStandardPaths::writableLocation(QStandardPaths::TempLocation).toStdString())),
      example_copy_prompter_([this](const QString& title, const QString& question) {
          switch (QMessageBox::question(this, title, question, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No)) {
              case QMessageBox::Yes:
                  return ExampleCopyChoice::kReplace;
              case QMessageBox::No:
                  return ExampleCopyChoice::kKeep;
              default:
                  return ExampleCopyChoice::kCancel;
          }
      }) {
    item_chooser_ = [this](const QString& title, const QString& label, const QStringList& items, const int current) {
        bool accepted = false;
        const QString item = QInputDialog::getItem(this, title, label, items, current, false, &accepted);
        return accepted ? item : QString();
    };
    setWindowTitle(QStringLiteral("Vecosim"));
    resize(kDefaultWidth, kDefaultHeight);
    setAcceptDrops(true);

    // Left viewport menu: one section per topic, scrollable.
    auto* menu = new QWidget(this);
    auto* menu_layout = new QVBoxLayout(menu);
    // The streams of a live run come first; the section is hidden with a single stream.
    menu_layout->addWidget(streams_panel_);
    for (QWidget* section : std::initializer_list<QWidget*> {view_options_panel_, lighting_panel_, visualizing_elements_panel_}) {
        menu_layout->addWidget(section);
        auto* separator = new QFrame(menu);
        separator->setFrameShape(QFrame::HLine);
        separator->setFrameShadow(QFrame::Sunken);
        menu_layout->addWidget(separator);
    }
    // The detected object sections, the sensor sections and the camera sections follow the
    // ground truth elements.
    menu_layout->addWidget(detected_objects_panel_);
    menu_layout->addWidget(sensors_panel_);
    menu_layout->addWidget(cameras_panel_);
    menu_layout->addStretch(1);
    // Always wide enough for its sections, also for sections added later, so it only scrolls vertically.
    auto* menu_scroll_area = new MenuScrollArea(menu, this);

    auto* view = new QWidget(this);
    auto* view_layout = new QVBoxLayout(view);
    view_layout->setContentsMargins(0, 0, 0, 0);
    view_layout->addWidget(scene_view_, 1);
    view_layout->addWidget(playback_bar_);
    // The playback shortcuts work while the 3D view or the playback bar has the focus (PlaybackBar).
    view->addActions(playback_bar_->Actions());

    // The 3D view gets as much space as possible.
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(menu_scroll_area);
    splitter->addWidget(view);
    splitter->setStretchFactor(1, 1);
    splitter->setCollapsible(1, false);
    visualization_ = splitter;

    // The Orchestration tab with the system, the Visualization tab with the 3D view (shown first).
    tabs_->setObjectName(QStringLiteral("main_tabs"));
    tabs_->addTab(orchestration_, tr("Orchestration"));
    tabs_->addTab(visualization_, tr("Visualization"));
    tabs_->setCurrentWidget(visualization_);
    setCentralWidget(tabs_);

    LoadSettings();
    connect(lighting_panel_, &LightingPanel::OptionsChanged, this, [this](const visualization::LightingOptions& options) {
        scene_view_->SetLighting(lighting_panel_->RenderedOptions());
        if (settings_ != nullptr) {
            SaveLightingOptions(*settings_, options);
        }
    });
    connect(lighting_panel_, &LightingPanel::ShowBoundingBoxesChanged, this, &MainWindow::ApplyVisibility);
    connect(lighting_panel_, &LightingPanel::ShowOccludedDetectionsChanged, this, [this](const bool show) {
        scene_view_->SetShowOccludedDetections(show);
        if (settings_ != nullptr) {
            SaveShowOccludedDetections(*settings_, show);
        }
    });
    connect(visualizing_elements_panel_, &VisualizingElementsPanel::OptionsChanged, this, &MainWindow::ApplyVisibility);

    CreateMenus();
    connect(orchestration_, &OrchestrationTab::RunRequested, this, [this] { RunSystem(); });
    connect(orchestration_, &OrchestrationTab::StopRequested, live_session_, &LiveSession::Stop);
    connect(orchestration_, &OrchestrationTab::ProblemsChanged, this, &MainWindow::UpdateSystemStatus);
    connect(orchestration_, &OrchestrationTab::DocumentChanged, this, [this] {
        if (title_shows_system_ || title_subject_.isEmpty()) {
            SetTitleSubject(orchestration_->DisplayName(), orchestration_->HasSystem());
        }
        UpdateTitle();
    });
    connect(orchestration_, &OrchestrationTab::StatusMessage, this, [this](const QString& message) {
        if (message.isEmpty()) {
            statusBar()->clearMessage();
        } else {
            statusBar()->showMessage(message);
        }
    });
    ConnectViewOptions();
    ConnectSensors();
    ConnectDetectedObjects();
    ConnectCameras();
    ConnectSession();
    ConnectTcpSession();
    ConnectLiveSession();
    statusBar()->showMessage(tr("Ready to open file or set TCP connection"));
    // The movement keys of the First Person camera go to the 3D view.
    scene_view_->setFocus();
}

void MainWindow::OpenTrace(const QString& path) {
    if (!ConfirmClosingLiveRun(tr("Do you want to stop the running simulation and open the trace?"))) {
        return;
    }
    if (osi::IsMcapFile(std::filesystem::u8path(path.toStdString()))) {
        OpenMcapTrace(path);
        return;
    }
    const QString file_name = QFileInfo(path).fileName();
    auto type = osi::MessageTypeFromTraceFileName(std::filesystem::u8path(path.toStdString()));
    if (type && !osi::IsDisplayable(*type)) {
        reporter_->Submit({report::Severity::kError, file_name.toStdString(),
                           "The trace contains " + std::string(osi::ToString(*type)) + " messages, which Vecosim cannot display.",
                           "Open a trace of ground truth (gt), sensor view (sv) or sensor data (sd)."});
        return;
    }
    if (!type) {
        type = AskMessageType(file_name);
    }
    if (type) {
        OpenTrace(path, *type);
    }
}

void MainWindow::OpenMcapTrace(const QString& path) {
    const std::string file_name = QFileInfo(path).fileName().toStdString();
    std::vector<osi::McapOsiChannel> channels;
    try {
        // A complete file lists its channels in the summary. A file without one, for example one cut off by a crash, is
        // scanned for them, and its chunks may be compressed.
        const WaitCursor wait_cursor;
        channels = osi::McapFile(std::filesystem::u8path(path.toStdString()), compression::DecompressMcapChunk).OsiChannels();
    } catch (const std::exception& error) {
        reporter_->Submit({report::Severity::kError, file_name, error.what(), "Check that the file exists and is an OSI multi channel trace file (.mcap)."});
        return;
    }
    std::vector<osi::McapOsiChannel> displayable;
    std::copy_if(channels.begin(), channels.end(), std::back_inserter(displayable), [](const osi::McapOsiChannel& channel) { return osi::IsDisplayable(channel.type); });
    if (displayable.empty()) {
        std::string types;
        for (const osi::McapOsiChannel& channel : channels) {
            types += (types.empty() ? "" : ", ") + std::string(osi::ToString(channel.type));
        }
        reporter_->Submit({report::Severity::kError, file_name,
                           channels.empty() ? "The file has no OSI channel." : "The file has only channels of " + types + " messages, which Vecosim cannot display.",
                           "Open a trace with a GroundTruth, SensorView or SensorData channel."});
        return;
    }
    std::size_t chosen = 0;
    if (displayable.size() > 1) {
        QStringList items;
        for (const osi::McapOsiChannel& channel : displayable) {
            items << tr("%1 (%2)").arg(QString::fromStdString(channel.topic), QString::fromLatin1(osi::ToString(channel.type).data()));
        }
        const QString item = item_chooser_(tr("OSI Channel"), tr("%1 has several OSI channels. Select the channel to show:").arg(QString::fromStdString(file_name)), items, 0);
        const auto index = items.indexOf(item);
        if (item.isEmpty() || index < 0) {
            return;
        }
        chosen = static_cast<std::size_t>(index);
    }
    OpenTrace(path, displayable.at(chosen).type, QString::fromStdString(displayable.at(chosen).topic));
}

void MainWindow::OpenTrace(const QString& path, const osi::OsiMessageType type, const QString& channel) {
    DisconnectTcp();
    LeaveLiveMode();
    ShowVisualization();
    playback_bar_->show();
    statusBar()->clearMessage();
    SetTitleSubject(QFileInfo(path).fileName(), false);
    // Relative model references are resolved against the trace folder.
    trace_directory_ = std::filesystem::u8path(QFileInfo(path).absolutePath().toStdString());
    scene_view_->Clear();
    scene_view_->ResetAssets();
    detected_objects_panel_->Reset();
    sensors_panel_->Reset(type == osi::OsiMessageType::kSensorData);
    streams_panel_->Clear();
    pending_live_serial_.reset();
    ResetCameras();
    playback_bar_->SetFrameCount(0);
    session_->Open(path, type, channel);
}

void MainWindow::ConnectTcp(const net::TcpConnectionSettings& settings) {
    session_->Close();
    LeaveLiveMode();
    ShowVisualization();
    pending_tcp_frame_.reset();
    last_tcp_settings_ = settings;
    SetTitleSubject(QString::fromStdString(net::Endpoint(settings)), false);
    // Relative model references cannot be resolved without a trace folder; absolute ones work.
    trace_directory_.clear();
    scene_view_->Clear();
    scene_view_->ResetAssets();
    detected_objects_panel_->Reset();
    sensors_panel_->Reset(settings.type == osi::OsiMessageType::kSensorData);
    streams_panel_->Clear();
    pending_live_serial_.reset();
    ResetCameras();
    playback_bar_->SetFrameCount(0);
    playback_bar_->hide();
    lighting_panel_->SetOpenMaterialColoringsAvailable(true);
    new_scene_pending_ = true;
    tcp_session_->Connect(settings);
}

void MainWindow::DisconnectTcp() { tcp_session_->Disconnect(); }

bool MainWindow::OpenSystem(const QString& path) {
    // Read first, so that a file that cannot be opened does not end a running simulation or ask to save.
    std::unique_ptr<editor::SystemEditor> system = orchestration_->ReadSystem(path);
    if (!system || !MaybeSaveChanges(tr("Do you want to save the changes of %1 before opening another system?").arg(orchestration_->DisplayName())) ||
        !ConfirmClosingLiveRun(tr("Do you want to stop the running simulation and open another system?"))) {
        return false;
    }
    // A finished run of another system is not restarted by Play: Run starts the open one.
    if (live_session_->IsOpen() && QFileInfo(live_session_->SystemPath()) != QFileInfo(path)) {
        LeaveLiveMode();
    }
    pending_run_.reset();
    // The run has ended (Close() unlocks the tab at once), so the tab takes the new system.
    if (!orchestration_->ShowSystem(std::move(system))) {
        return false;
    }
    SetTitleSubject(orchestration_->DisplayName(), true);
    AddRecentSystem(orchestration_->SystemPath());
    tabs_->setCurrentWidget(orchestration_);
    return true;
}

bool MainWindow::NewSystem() {
    if (live_session_->IsEngineActive()) {
        statusBar()->showMessage(tr("Stop the running simulation to create a new system."));
        return false;
    }
    if (!MaybeSaveChanges(tr("Do you want to save the changes of %1 before creating a new system?").arg(orchestration_->DisplayName()))) {
        return false;
    }
    if (live_session_->IsOpen()) {
        LeaveLiveMode();  // a finished run of the old system is not restarted by Play
    }
    pending_run_.reset();
    if (!orchestration_->NewSystem()) {
        return false;
    }
    SetTitleSubject(orchestration_->DisplayName(), true);
    tabs_->setCurrentWidget(orchestration_);
    return true;
}

bool MainWindow::SaveSystem() {
    if (!orchestration_->HasSystem()) {
        return false;
    }
    if (orchestration_->IsUntitled()) {
        return SaveSystemAs();
    }
    if (!orchestration_->Save()) {
        return false;
    }
    statusBar()->showMessage(tr("Saved %1").arg(orchestration_->DisplayName()));
    AddRecentSystem(orchestration_->SystemPath());
    return true;
}

bool MainWindow::SaveSystemAs(const QString& path) {
    if (!orchestration_->HasSystem()) {
        return false;
    }
    QString file = path;
    if (file.isEmpty()) {
        const QString suggested = orchestration_->IsUntitled() ? QStringLiteral("system.ssd") : orchestration_->SystemPath();
        file = save_file_chooser_(tr("Save System As"), suggested);
        if (file.isEmpty()) {
            return false;
        }
    }
    if (!file.endsWith(QStringLiteral(".ssd"), Qt::CaseInsensitive)) {
        file += QStringLiteral(".ssd");
    }
    if (!orchestration_->SaveAs(file)) {
        return false;
    }
    SetTitleSubject(orchestration_->DisplayName(), true);
    statusBar()->showMessage(tr("Saved %1").arg(orchestration_->DisplayName()));
    AddRecentSystem(orchestration_->SystemPath());
    return true;
}

bool MainWindow::MaybeSaveChanges(const QString& question) {
    if (!orchestration_->IsModified()) {
        return true;
    }
    switch (save_prompter_(tr("The system has unsaved changes"), question)) {
        case SaveChoice::kSave:
            return SaveSystem();
        case SaveChoice::kDiscard:
            return true;
        case SaveChoice::kCancel:
            break;
    }
    return false;
}

bool MainWindow::SaveBeforeRunning() {
    // Only saved files run, so a headless run of the file gives the same result.
    if (!orchestration_->IsModified() && !orchestration_->IsUntitled()) {
        return true;
    }
    const QString question =
        orchestration_->IsUntitled() ? tr("The system has not been saved yet. Save it to run it?") : tr("Save changes before running? Only the saved file runs.");
    return confirmer_(tr("Save changes before running?"), question) && SaveSystem();
}

void MainWindow::AddRecentSystem(const QString& path) {
    if (path.isEmpty()) {
        return;
    }
    recent_systems_ = WithRecentSystem(recent_systems_, QFileInfo(path).absoluteFilePath());
    if (settings_ != nullptr) {
        SaveRecentSystems(*settings_, recent_systems_);
    }
    FillRecentSystemsMenu();
}

void MainWindow::FillRecentSystemsMenu() {
    if (recent_systems_menu_ == nullptr) {
        return;
    }
    recent_systems_menu_->clear();
    for (const QString& path : recent_systems_) {
        QAction* action = recent_systems_menu_->addAction(QFileInfo(path).fileName());
        action->setToolTip(path);
        action->setStatusTip(path);
        connect(action, &QAction::triggered, this, [this, path] {
            if (!QFileInfo::exists(path)) {
                // A file that is gone is removed from the list when chosen.
                reporter_->Submit({report::Severity::kWarning, path.toStdString(), "The system file no longer exists.", "It was removed from File > Open Recent."});
                recent_systems_.removeAll(path);
                if (settings_ != nullptr) {
                    SaveRecentSystems(*settings_, recent_systems_);
                }
                FillRecentSystemsMenu();
                return;
            }
            OpenSystem(path);
        });
    }
    recent_systems_menu_->setEnabled(!recent_systems_.isEmpty());
}

void MainWindow::SetTitleSubject(const QString& subject, const bool system) {
    title_subject_ = subject;
    title_shows_system_ = system;
    UpdateTitle();
}

void MainWindow::UpdateTitle() {
    if (title_subject_.isEmpty()) {
        setWindowTitle(QStringLiteral("Vecosim"));
        setWindowModified(false);
        return;
    }
    // The modified marker [*] belongs to the open system only.
    if (title_shows_system_) {
        setWindowTitle(QStringLiteral("%1[*] - Vecosim").arg(title_subject_));
        setWindowModified(orchestration_->IsModified());
    } else {
        setWindowModified(false);
        setWindowTitle(QStringLiteral("%1 - Vecosim").arg(title_subject_));
    }
}

bool MainWindow::RunSystem(const RunStart start) {
    if (!orchestration_->HasSystem() || live_session_->IsEngineActive() || !SaveBeforeRunning()) {
        return false;
    }
    // The FMUs' problems are known only once their interfaces are read; the run then starts (UpdateSystemStatus()).
    if (!orchestration_->InterfacesComplete()) {
        pending_run_ = start;
        statusBar()->showMessage(tr("Reading the FMUs; the system runs as soon as they are read."));
        return true;
    }
    pending_run_.reset();
    // A system with Errors is not started; each Error is reported once per file.
    const auto& problems = orchestration_->Problems();
    const editor::ProblemCounts counts = editor::CountProblems(problems);
    if (counts.errors > 0) {
        for (const auto& problem : problems) {
            if (problem.report.severity == report::Severity::kError) {
                reporter_->Submit(problem.report);
            }
        }
        statusBar()->showMessage(
            tr("The system has %n error(s) and cannot be run; Check Configuration in the Orchestration tab lists them.", nullptr, static_cast<int>(counts.errors)));
        return false;
    }
    if (!ConfirmClosingTcpConnection(tr("Do you want to disconnect and run the system?"))) {
        return false;
    }
    StartLiveRun(orchestration_->SystemPath(), start == RunStart::kRun);
    return true;
}

bool MainWindow::ShowsOrchestration() const { return tabs_->currentWidget() == orchestration_; }

void MainWindow::StartLiveRun(const QString& path, const bool run_at_once) {
    DisconnectTcp();
    session_->Close();
    ShowVisualization();
    statusBar()->clearMessage();
    SetTitleSubject(orchestration_->DisplayName(), true);
    // Relative model references are resolved against the system's folder until the scenario folder is known.
    trace_directory_ = std::filesystem::u8path(QFileInfo(path).absolutePath().toStdString());
    scene_view_->Clear();
    scene_view_->ResetAssets();
    detected_objects_panel_->Reset();
    sensors_panel_->Reset(false);
    streams_panel_->Clear();
    pending_live_serial_.reset();
    ResetCameras();
    playback_bar_->show();
    playback_bar_->SetLiveMode(true);
    lighting_panel_->SetOpenMaterialColoringsAvailable(true);
    ShowLastRunTraces({});
    live_has_visualizer_ = true;
    new_scene_pending_ = true;
    // The system's stored pacing is the run's initial pacing; without one, the playback bar's last choice.
    const ssp::SsdDocument* document = orchestration_->Document();
    // Only the saved file runs, so the document is the file; otherwise the engine resolves the file's pacing.
    const bool document_is_file = document != nullptr && !orchestration_->IsModified() && orchestration_->SystemPath() == path;
    live_session_->Open(QFileInfo(path).absoluteFilePath(), run_at_once, document_is_file ? document->experiment.pacing : std::nullopt);
}

void MainWindow::ShowVisualization() { tabs_->setCurrentWidget(visualization_); }

void MainWindow::UpdateSystemStatus() {
    const QString text = orchestration_->StatusText();
    system_status_->setText(text);
    system_status_->setVisible(!text.isEmpty());
    if (pending_run_ && orchestration_->InterfacesComplete()) {
        const RunStart start = *pending_run_;
        pending_run_.reset();
        RunSystem(start);
    }
}

LiveSession* MainWindow::GetLiveSession() const { return live_session_; }

void MainWindow::SetSessionLog(const std::filesystem::path& session_log) {
    live_session_->SetSessionLog(session_log);
    log_directory_ = session_log.empty() ? std::filesystem::path() : session_log.parent_path();
}

void MainWindow::SetConfirmer(Confirmer confirmer) { confirmer_ = std::move(confirmer); }

void MainWindow::SetSavePrompter(SavePrompter prompter) { save_prompter_ = std::move(prompter); }

void MainWindow::SetSaveFileChooser(FileChooser chooser) { save_file_chooser_ = std::move(chooser); }

void MainWindow::SetItemChooser(ItemChooser chooser) { item_chooser_ = std::move(chooser); }

SceneView* MainWindow::GetSceneView() const { return scene_view_; }

TraceSession* MainWindow::GetTraceSession() const { return session_; }

TcpSession* MainWindow::GetTcpSession() const { return tcp_session_; }

void MainWindow::ShowSettings() {
    if (settings_dialog_ == nullptr) {
        settings_dialog_ = new SettingsDialog(render_options_, warning_options_, scene_view_->MaxSamples(), this);
        if (settings_ != nullptr && settings_->contains(kSettingsWindowSize)) {
            settings_dialog_->resize(settings_->value(kSettingsWindowSize).toSize());
        }
        connect(settings_dialog_, &SettingsDialog::OptionsChanged, this, [this](const visualization::RenderOptions& options) {
            render_options_ = options;
            scene_view_->SetRenderOptions(options);
            if (settings_ != nullptr) {
                SaveRenderOptions(*settings_, options);
            }
        });
        connect(settings_dialog_, &SettingsDialog::WarningOptionsChanged, this, [this](const visualization::WarningOptions& warnings) {
            warning_options_ = warnings;
            scene_view_->SetWarningOptions(warnings);
            if (settings_ != nullptr) {
                SaveWarningOptions(*settings_, warnings);
            }
        });
        connect(settings_dialog_, &QDialog::finished, this, [this] {
            if (settings_ != nullptr) {
                settings_->setValue(kSettingsWindowSize, settings_dialog_->size());
            }
        });
    }
    settings_dialog_->show();
    settings_dialog_->raise();
    settings_dialog_->activateWindow();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (!DroppedFile(event->mimeData()).isEmpty()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    const QString path = DroppedFile(event->mimeData());
    if (path.isEmpty()) {
        return;
    }
    event->acceptProposedAction();
    if (IsSystemFile(path)) {
        // Opening a system does not touch a TCP connection; running it does (RunSystem()).
        OpenSystem(path);
    } else if (ConfirmClosingTcpConnection(tr("Do you want to disconnect and open a trace file?"))) {
        OpenTrace(path);
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!MaybeSaveChanges(tr("Do you want to save the changes of %1 before quitting?").arg(orchestration_->DisplayName())) ||
        !ConfirmClosingLiveRun(tr("Do you want to stop the running simulation and quit Vecosim?"))) {
        event->ignore();
        return;
    }
    live_session_->Close();
    QMainWindow::closeEvent(event);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    // A minimized window draws nothing, so the frame a client/server sender waits for is released.
    if (event->type() == QEvent::WindowStateChange && isMinimized() && pending_tcp_frame_) {
        const std::size_t index = pending_tcp_frame_->index;
        pending_tcp_frame_.reset();
        tcp_session_->AcknowledgeFrame(index);
    }
}

void MainWindow::CreateMenus() {
    // File: the system first, then the trace, TCP and settings entries.
    QMenu* file_menu = menuBar()->addMenu(tr("&File"));
    file_menu->setObjectName(QStringLiteral("file_menu"));
    QAction* new_action = file_menu->addAction(tr("&New System"));
    new_action->setObjectName(QStringLiteral("new_system"));
    new_action->setShortcut(QKeySequence::New);
    connect(new_action, &QAction::triggered, this, &MainWindow::NewSystem);

    QAction* open_system_action = file_menu->addAction(tr("&Open..."));
    open_system_action->setObjectName(QStringLiteral("open_system"));
    open_system_action->setShortcut(QKeySequence::Open);
    connect(open_system_action, &QAction::triggered, this, &MainWindow::ShowOpenSystemDialog);

    recent_systems_menu_ = file_menu->addMenu(tr("Open &Recent"));
    recent_systems_menu_->setObjectName(QStringLiteral("recent_systems"));
    FillRecentSystemsMenu();

    QAction* save_action = file_menu->addAction(tr("&Save"));
    save_action->setObjectName(QStringLiteral("save_system"));
    save_action->setShortcut(QKeySequence::Save);
    connect(save_action, &QAction::triggered, this, &MainWindow::SaveSystem);

    QAction* save_as_action = file_menu->addAction(tr("Save &As..."));
    save_as_action->setObjectName(QStringLiteral("save_system_as"));
    save_as_action->setShortcut(QKeySequence::SaveAs);
    connect(save_as_action, &QAction::triggered, this, [this] { SaveSystemAs(); });
    // Saving needs an open system.
    const auto update_save_actions = [this, save_action, save_as_action] {
        save_action->setEnabled(orchestration_->HasSystem());
        save_as_action->setEnabled(orchestration_->HasSystem());
    };
    connect(orchestration_, &OrchestrationTab::DocumentChanged, this, update_save_actions);
    update_save_actions();

    file_menu->addSeparator();
    QAction* open_action = file_menu->addAction(tr("Open OSI &Trace..."));
    open_action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
    connect(open_action, &QAction::triggered, this, &MainWindow::ShowOpenTraceDialog);

    // The traces of the last live run, each opened like any trace.
    traces_menu_ = file_menu->addMenu(tr("Traces of the &Last Run"));
    traces_menu_->setObjectName(QStringLiteral("last_run_traces"));
    traces_menu_->setEnabled(false);

    QAction* tcp_action = file_menu->addAction(tr("Set TCP &Connection..."));
    tcp_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
    connect(tcp_action, &QAction::triggered, this, &MainWindow::ShowTcpConnectionDialog);

    QAction* settings_action = file_menu->addAction(tr("&Settings..."));
    settings_action->setShortcut(QKeySequence::Preferences);
    settings_action->setMenuRole(QAction::PreferencesRole);
    connect(settings_action, &QAction::triggered, this, &MainWindow::ShowSettings);

    file_menu->addSeparator();
    QAction* quit_action = file_menu->addAction(tr("&Quit"));
    quit_action->setShortcut(QKeySequence::Quit);
    quit_action->setMenuRole(QAction::QuitRole);
    connect(quit_action, &QAction::triggered, this, &QMainWindow::close);

    // Edit: the editing actions of the Orchestration tab.
    QMenu* edit_menu = menuBar()->addMenu(tr("&Edit"));
    edit_menu->setObjectName(QStringLiteral("edit_menu"));
    edit_menu->addAction(orchestration_->UndoAction());
    edit_menu->addAction(orchestration_->RedoAction());
    edit_menu->addSeparator();
    edit_menu->addAction(orchestration_->DeleteAction());
    edit_menu->addAction(orchestration_->RenameAction());
    edit_menu->addAction(orchestration_->SelectAllAction());

    // View: loading the 3D models again from disk. Models are kept across traces and runs while their files are
    // unchanged; this catches the changes the file checks cannot see, e.g. a file replaced with the same size and time.
    QMenu* view_menu = menuBar()->addMenu(tr("&View"));
    view_menu->setObjectName(QStringLiteral("view_menu"));
    QAction* reload_models_action = view_menu->addAction(tr("&Reload 3D Models"));
    reload_models_action->setObjectName(QStringLiteral("reload_models"));
    reload_models_action->setToolTip(tr("Load all 3D models of the scene again from disk"));
    connect(reload_models_action, &QAction::triggered, scene_view_, &SceneView::ReloadAssets);

    // The playback actions live on the playback bar and the 3D view, the simulation actions on
    // the Orchestration tab's toolbar and canvas: they need no menus of their own. Run (F5) and Stop (Shift+F5) work in
    // the whole window, as before; Check Configuration and the recording actions only in the Orchestration tab.
    addActions({orchestration_->RunAction(), orchestration_->StopAction()});

    system_status_ = new QLabel(this);
    system_status_->setObjectName(QStringLiteral("system_status"));
    statusBar()->addPermanentWidget(system_status_);
    system_status_->hide();

    traces_button_ = new QToolButton(this);
    traces_button_->setObjectName(QStringLiteral("open_last_run_trace"));
    traces_button_->setText(tr("Open Trace"));
    traces_button_->setToolTip(tr("Open a trace written by the last run"));
    traces_button_->setMenu(traces_menu_);
    traces_button_->setPopupMode(QToolButton::InstantPopup);
    traces_button_->setAutoRaise(true);
    statusBar()->addPermanentWidget(traces_button_);
    traces_button_->hide();

    // Help menu: the documentation first, as on every platform, then the examples, then what helps with problems. The
    // online pages are those of the running version (about/online_help.h) and open in the default web browser.
    QMenu* help_menu = menuBar()->addMenu(tr("&Help"));
    help_menu->setObjectName(QStringLiteral("help_menu"));
    const auto add_web_page = [this, help_menu](const QString& text, const QString& name, const std::string& address) {
        const QUrl url(QString::fromStdString(address));
        QAction* action = help_menu->addAction(text);
        action->setObjectName(name);
        action->setStatusTip(url.toString());
        connect(action, &QAction::triggered, this, [this, url] { OpenWebPage(url); });
        return action;
    };
    add_web_page(tr("&Quick Start"), QStringLiteral("open_quick_start"), about::DocumentationUrl(about::DocumentationPage::kQuickStart));
    QAction* manual_action = add_web_page(tr("User &Manual"), QStringLiteral("open_user_manual"), about::DocumentationUrl(about::DocumentationPage::kUserManual));
    manual_action->setShortcut(QKeySequence::HelpContents);
    help_menu->addSeparator();
    QAction* shortcuts_action = help_menu->addAction(tr("&Keyboard Shortcuts"));
    shortcuts_action->setObjectName(QStringLiteral("show_shortcuts"));
    connect(shortcuts_action, &QAction::triggered, this, &MainWindow::ShowShortcuts);
    add_web_page(tr("Keyboard Shortcuts (&Online)"), QStringLiteral("open_shortcuts_reference"), about::DocumentationUrl(about::DocumentationPage::kKeyboardShortcuts));
    help_menu->addSeparator();
    QAction* example_action = help_menu->addAction(tr("Open &Example Trace"));
    example_action->setObjectName(QStringLiteral("open_example_trace"));
    connect(example_action, &QAction::triggered, this, &MainWindow::OpenExampleTrace);
    example_systems_menu_ = new ExampleSystemsMenu(help_menu);
    help_menu->addMenu(example_systems_menu_);
    connect(example_systems_menu_, &ExampleSystemsMenu::ExampleChosen, this, [this](const platform::ExampleSystem& example) { OpenExampleSystem(example); });
    help_menu->addSeparator();
    add_web_page(tr("Report a &Problem"), QStringLiteral("report_problem"), std::string(about::kReportProblemUrl));
    QAction* log_folder_action = help_menu->addAction(tr("Open &Log Folder"));
    log_folder_action->setObjectName(QStringLiteral("open_log_folder"));
    connect(log_folder_action, &QAction::triggered, this, &MainWindow::OpenLogFolder);
    help_menu->addSeparator();
    QAction* about_action = help_menu->addAction(tr("&About Vecosim"));
    about_action->setObjectName(QStringLiteral("show_about"));
    about_action->setMenuRole(QAction::AboutRole);
    connect(about_action, &QAction::triggered, this, &MainWindow::ShowAbout);
}

void MainWindow::ShowLastRunTraces(const QStringList& traces) {
    last_run_traces_ = traces;
    traces_menu_->clear();
    for (const QString& trace : traces) {
        QAction* action = traces_menu_->addAction(QFileInfo(trace).fileName());
        action->setToolTip(trace);
        action->setStatusTip(trace);
        connect(action, &QAction::triggered, this, [this, trace] { OpenTrace(trace); });
    }
    traces_menu_->setEnabled(!traces.isEmpty());
    traces_button_->setVisible(!traces.isEmpty());
    traces_button_->setText(traces.size() == 1 ? tr("Open Trace") : tr("Open Trace (%1)").arg(traces.size()));
}

void MainWindow::SetLogDirectory(const std::filesystem::path& directory) { log_directory_ = directory; }

void MainWindow::SetExampleTrace(const std::filesystem::path& path) { example_trace_ = path; }

void MainWindow::SetUrlOpener(UrlOpener opener) { url_opener_ = std::move(opener); }

void MainWindow::OpenLogFolder() {
    if (log_directory_.empty()) {
        reporter_->Submit({report::Severity::kWarning, "Log files", "No log folder is known on this system, so no log file is written.",
                           "On Linux, set HOME or XDG_STATE_HOME; on Windows, set LOCALAPPDATA."});
        return;
    }
    const std::string folder = log_directory_.u8string();
    std::error_code error;
    std::filesystem::create_directories(log_directory_, error);
    if (error) {
        reporter_->Submit(
            {report::Severity::kError, folder, "The log folder could not be created: " + report::ErrorText(error) + ".", "Check the permissions of its parent folder."});
        return;
    }
    if (!url_opener_(QUrl::fromLocalFile(QString::fromStdString(folder)))) {
        reporter_->Submit({report::Severity::kWarning, folder, "The log folder could not be opened in the file manager.", "Open the folder in a file manager yourself."});
    }
}

void MainWindow::OpenWebPage(const QUrl& url) {
    if (!url_opener_(url)) {
        const std::string address = url.toString().toStdString();
        reporter_->Submit({report::Severity::kWarning, address, "The web page could not be opened in the web browser.",
                           "Open " + address + " in a web browser yourself, or set a default web browser in the system settings."});
    }
}

void MainWindow::OpenExampleTrace() {
    if (example_trace_.empty()) {
        reporter_->Submit({report::Severity::kWarning, "Installation", "The example trace was not found.", "Reinstall Vecosim."});
        return;
    }
    if (ConfirmClosingTcpConnection(tr("Do you want to disconnect and open a trace file?"))) {
        OpenTrace(QString::fromStdString(example_trace_.u8string()));
    }
}

void MainWindow::SetExampleSystems(std::vector<platform::ExampleSystem> examples) { example_systems_menu_->SetExamples(std::move(examples)); }

void MainWindow::SetExampleCopyRoot(const std::filesystem::path& directory) { example_copy_root_ = directory; }

void MainWindow::SetExampleCopyPrompter(ExampleCopyPrompter prompter) { example_copy_prompter_ = std::move(prompter); }

bool MainWindow::OpenExampleSystem(const platform::ExampleSystem& example) {
    // The installed examples are read-only, and a run writes next to its system file: open a copy.
    const std::filesystem::path folder = editor::ExampleCopyDirectory(example_copy_root_, example.name);
    std::filesystem::path copy = folder / example.ssd.filename();
    try {
        // Also before an existing copy is opened: the temporary folder may be shared with other users.
        editor::PrepareExampleCopyDirectory(folder);
        std::error_code error;
        if (std::filesystem::exists(copy, error)) {
            const QString question = tr("A copy of the example %1 already exists in %2.\n\nReplace it with a fresh copy of the example? Your changes to the copy are lost; "
                                        "traces of earlier runs are kept. Choose No to open the existing copy (after an update or a move of Vecosim, choose Yes).")
                                         .arg(QString::fromStdString(example.title), QString::fromStdString(folder.u8string()));
            switch (example_copy_prompter_(tr("Open Example System"), question)) {
                case ExampleCopyChoice::kReplace:
                    copy = editor::CopyExampleSystem(example.ssd, folder, *reporter_);
                    break;
                case ExampleCopyChoice::kKeep:
                    break;
                case ExampleCopyChoice::kCancel:
                    return false;
            }
        } else {
            copy = editor::CopyExampleSystem(example.ssd, folder, *reporter_);
        }
    } catch (const cosim::ReportedError& copy_error) {
        reporter_->Submit(copy_error.Report());
        return false;
    } catch (const std::filesystem::filesystem_error& copy_error) {
        reporter_->Submit({report::Severity::kError, folder.u8string(), std::string("The example could not be copied: ") + copy_error.what() + ".",
                           "Check that the temporary folder is writable and has free space."});
        return false;
    }
    return OpenSystem(QString::fromStdString(copy.u8string()));
}

std::vector<ShortcutGroup> MainWindow::ShortcutGroups() const {
    // The menus first, with where their shortcuts act if not in the whole window; then the actions that have no menu:
    // the playback bar's and the Orchestration tab's simulation and recording actions.
    const std::map<QString, QString> titles {{QStringLiteral("edit_menu"), tr("Edit (Orchestration tab)")}};
    std::vector<ShortcutGroup> groups;
    for (const QAction* entry : menuBar()->actions()) {
        const QMenu* menu = entry->menu();
        if (menu == nullptr || menu->objectName() == QStringLiteral("help_menu")) {
            continue;
        }
        const auto title = titles.find(menu->objectName());
        groups.push_back(MenuShortcuts(*menu, title == titles.end() ? QString() : title->second));
    }
    ShortcutGroup playback {tr("Playback (3D view and playback bar)"), ShortcutEntries(playback_bar_->Actions())};
    if (!playback.entries.empty()) {
        playback.entries.front().description = tr("Play/Pause");  // the text of the action follows the state
    }
    groups.push_back(std::move(playback));
    groups.push_back(ShortcutGroup {tr("Simulation"), ShortcutEntries({orchestration_->RunAction(), orchestration_->StopAction(), orchestration_->CheckConfigurationAction()})});
    groups.push_back(ShortcutGroup {tr("Recording (Orchestration tab)"), ShortcutEntries({orchestration_->RecordOutputAction(), orchestration_->RecordAllAction()})});
    if (const auto* help = menuBar()->findChild<QMenu*>(QStringLiteral("help_menu"))) {
        groups.push_back(MenuShortcuts(*help));
    }
    const auto key = [](const QKeySequence& sequence) { return sequence.toString(QKeySequence::NativeText); };
    const QString left = key(QKeySequence(Qt::Key_Left));
    const QString right = key(QKeySequence(Qt::Key_Right));
    const QString up = key(QKeySequence(Qt::Key_Up));
    const QString down = key(QKeySequence(Qt::Key_Down));
    const QString arrows = QStringLiteral("%1, %2, %3, %4").arg(left, right, up, down);
    const QString shift_arrows = QStringLiteral("%1, %2, %3, %4")
                                     .arg(key(QKeySequence(Qt::SHIFT | Qt::Key_Left)), key(QKeySequence(Qt::SHIFT | Qt::Key_Right)), key(QKeySequence(Qt::SHIFT | Qt::Key_Up)),
                                          key(QKeySequence(Qt::SHIFT | Qt::Key_Down)));
    ShortcutGroup tab {tr("Orchestration tab"), ShortcutEntries(orchestration_->ZoomActions())};
    if (!tab.entries.empty()) {
        tab.entries.back().description = tr("Zoom to 100%");
    }
    groups.push_back(std::move(tab));
    groups.push_back(ShortcutGroup {
        tr("Orchestration canvas (while it has the keyboard focus)"),
        {
            {QStringLiteral("%1, %2").arg(key(QKeySequence(Qt::Key_Tab)), key(QKeySequence(Qt::SHIFT | Qt::Key_Tab))), tr("Select the next or previous node")},
            {arrows, tr("Move the selected nodes (one undo step per key sequence)")},
            {shift_arrows, tr("Move the selected nodes in larger steps")},
            {key(QKeySequence(Qt::Key_F)), tr("Fit: show the whole system")},
            {key(QKeySequence(Qt::Key_Escape)), tr("Clear the selection")},
        },
    });
    groups.push_back(ShortcutGroup {
        tr("Main window"),
        {{QStringLiteral("%1, %2").arg(key(QKeySequence(Qt::CTRL | Qt::Key_Tab)), key(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab))),
          tr("Switch between the Orchestration and Visualization tabs")}},
    });
    // The keys handled by SystemCanvasView and SceneView themselves; keep in step with their key handlers.
    groups.push_back(ShortcutGroup {
        tr("3D view (while it has the keyboard focus)"),
        {
            {QStringLiteral("%1, %2").arg(key(QKeySequence(Qt::Key_W)), key(QKeySequence(Qt::Key_S))), tr("Move the camera forward or backward")},
            {QStringLiteral("%1, %2").arg(key(QKeySequence(Qt::Key_A)), key(QKeySequence(Qt::Key_D))), tr("Move the camera left or right")},
            {QStringLiteral("%1, %2").arg(key(QKeySequence(Qt::Key_E)), key(QKeySequence(Qt::Key_Q))), tr("Move the camera up or down")},
        },
    });
    return groups;
}

void MainWindow::ShowShortcuts() {
    // Built when opened, so that it shows the shortcuts as they are now.
    if (shortcuts_dialog_ != nullptr) {
        shortcuts_dialog_->deleteLater();
    }
    shortcuts_dialog_ = new ShortcutsDialog(ShortcutGroups(), this);
    shortcuts_dialog_->show();
    shortcuts_dialog_->raise();
    shortcuts_dialog_->activateWindow();
}

void MainWindow::ShowAbout() {
    if (about_dialog_ == nullptr) {
        about_dialog_ = new AboutDialog(this);
    }
    about_dialog_->show();
    about_dialog_->raise();
    about_dialog_->activateWindow();
}

void MainWindow::LoadSettings() {
    lighting_panel_->SetShowBoundingBoxes(visualization::SceneVisibility {}.bounding_boxes);
    if (settings_ != nullptr) {
        view_options_panel_->SetSettings(LoadCameraSettings(*settings_));
        lighting_panel_->SetOptions(LoadLightingOptions(*settings_));
        render_options_ = LoadRenderOptions(*settings_);
        warning_options_ = LoadWarningOptions(*settings_);
        const visualization::SceneVisibility visibility = LoadSceneVisibility(*settings_);
        visualizing_elements_panel_->SetOptions(visibility);
        lighting_panel_->SetShowBoundingBoxes(visibility.bounding_boxes);
        lighting_panel_->SetShowOccludedDetections(LoadShowOccludedDetections(*settings_));
        detected_objects_panel_->SetOptions(LoadDetectedObjectOptions(*settings_));
        last_tcp_settings_ = LoadTcpConnectionSettings(*settings_);
        // The live session remembers the user's pacing choice for every following run, also after a restart.
        live_session_->SetSettings(settings_);
        orchestration_->SetSettings(settings_);
        recent_systems_ = LoadRecentSystems(*settings_);
    }
    const scene::CameraSettings camera = view_options_panel_->Settings();
    scene_view_->SetCameraMode(camera.mode);
    scene_view_->SetCameraSpeed(camera.speed);
    scene_view_->SetVisibility(CurrentVisibility());
    scene_view_->SetLighting(lighting_panel_->RenderedOptions());
    scene_view_->SetRenderOptions(render_options_);
    scene_view_->SetWarningOptions(warning_options_);
    scene_view_->SetShowOccludedDetections(lighting_panel_->ShowOccludedDetections());
    scene_view_->SetDetectedObjectOptions(detected_objects_panel_->Options());
}

void MainWindow::ConnectViewOptions() {
    // The controls of the panel take no keyboard focus; the 3D view keeps it for the movement keys.
    const auto save = [this] {
        if (settings_ != nullptr) {
            SaveCameraSettings(*settings_, view_options_panel_->Settings());
        }
    };
    connect(view_options_panel_, &ViewOptionsPanel::ModeChanged, this, [this, save](const scene::CameraMode mode) {
        scene_view_->SetCameraMode(mode);
        scene_view_->setFocus();
        save();
    });
    connect(view_options_panel_, &ViewOptionsPanel::SpeedChanged, this, [this, save](const float speed) {
        scene_view_->SetCameraSpeed(speed);
        save();
    });
    connect(view_options_panel_, &ViewOptionsPanel::TrackedObjectChanged, this, [this](const std::uint64_t id) {
        scene_view_->SetTrackedObject(id);
        scene_view_->setFocus();
    });
    connect(view_options_panel_, &ViewOptionsPanel::ResetRequested, this, [this] {
        scene_view_->ResetCamera();
        scene_view_->setFocus();
    });
    connect(scene_view_, &SceneView::TrackingTargetsChanged, this,
            [this] { view_options_panel_->SetTrackingTargets(scene_view_->TrackingTargets(), scene_view_->TrackedObject()); });
}

void MainWindow::ConnectSensors() {
    // A sensor seen for the first time starts with its saved style; every change is applied and saved at once.
    sensors_panel_->SetStyleProvider(
        [this](const visualization::PointCloudId& id) { return settings_ != nullptr ? LoadPointCloudStyle(*settings_, id) : visualization::DefaultStyle(id.kind); });
    connect(sensors_panel_, &SensorsPanel::StylesChanged, this, [this] { scene_view_->SetPointCloudStyles(sensors_panel_->Styles()); });
    connect(sensors_panel_, &SensorsPanel::StyleChanged, this, [this](const visualization::PointCloudId& id, const visualization::PointCloudStyle& style) {
        scene_view_->SetPointCloudStyles(sensors_panel_->Styles());
        if (settings_ != nullptr) {
            SavePointCloudStyle(*settings_, id, style);
        }
    });
}

void MainWindow::ConnectDetectedObjects() {
    // Every change is applied and saved at once.
    connect(detected_objects_panel_, &DetectedObjectsPanel::OptionsChanged, this, [this](const visualization::DetectedObjectOptions& options) {
        scene_view_->SetDetectedObjectOptions(options);
        if (settings_ != nullptr) {
            SaveDetectedObjectOptions(*settings_, options);
        }
    });
}

void MainWindow::ConnectSession() {
    // In live mode the playback bar runs, pauses and steps the system; see ConnectLiveSession().
    connect(playback_bar_, &PlaybackBar::PreviousRequested, this, [this] {
        if (!playback_bar_->IsLiveMode()) {
            session_->Previous();
        }
    });
    connect(playback_bar_, &PlaybackBar::PlayPauseRequested, this, [this] {
        if (!playback_bar_->IsLiveMode()) {
            session_->PlayPause();
        } else if (live_session_->Commands().pause) {
            live_session_->Pause();
        } else {
            live_session_->Play();
        }
    });
    connect(playback_bar_, &PlaybackBar::NextRequested, this, [this] {
        if (playback_bar_->IsLiveMode()) {
            live_session_->Step();
        } else {
            session_->Next();
        }
    });
    connect(playback_bar_, &PlaybackBar::SeekRequested, this, [this](const int frame) {
        if (!playback_bar_->IsLiveMode()) {
            session_->Seek(frame);
        }
    });

    connect(session_, &TraceSession::TraceOpened, this, [this](const QString& /*name*/, const int frame_count) {
        playback_bar_->SetFrameCount(frame_count);
        new_scene_pending_ = true;
        // The objects of a trace may come with OpenMATERIAL 3D assets.
        lighting_panel_->SetOpenMaterialColoringsAvailable(true);
    });
    // Opening a trace clears the scene and the previous trace (OpenTrace(), TraceSession::Open()), so after a failed
    // open no trace is shown and the OpenMATERIAL 3D colorings have nothing to color.
    connect(session_, &TraceSession::OpenFailed, this, [this] { lighting_panel_->SetOpenMaterialColoringsAvailable(false); });
    connect(session_, &TraceSession::PositionChanged, playback_bar_, &PlaybackBar::SetPosition);
    connect(session_, &TraceSession::PlayingChanged, playback_bar_, &PlaybackBar::SetPlaying);
    connect(session_, &TraceSession::FrameChanged, this, [this](const data::Frame& /*frame*/) { ShowFrameSet(session_->Model().Snapshot(), trace_directory_); });
    // Only reading a trace file shows "Loading trace file..."; receiving a TCP stream does not.
    connect(session_, &TraceSession::LoadingChanged, scene_view_, &SceneView::SetTraceFileLoading);
}

void MainWindow::ConnectTcpSession() {
    connect(tcp_session_, &TcpSession::StatusChanged, this, [this](const QString& text) { statusBar()->showMessage(text); });
    // The camera is reset for the first frame of a connection only, so it stays where the user moved it.
    connect(tcp_session_, &TcpSession::FrameChanged, this, [this](const data::Frame& frame) {
        ShowFrameSet(tcp_session_->Model().Snapshot(), {});
        AwaitCompleteRender(frame.index);
    });
    connect(scene_view_, &SceneView::FrameCompleted, this, [this](const quint64 serial) {
        // Only the completion of the content set for the pending frame counts, not that of an older one.
        if (pending_tcp_frame_ && pending_tcp_frame_->content_serial == serial) {
            const std::size_t index = pending_tcp_frame_->index;
            pending_tcp_frame_.reset();
            tcp_session_->AcknowledgeFrame(index);
        }
        // A later content (a newer frame set) completes the live session's first frame set as well.
        if (pending_live_serial_ && serial >= *pending_live_serial_) {
            pending_live_serial_.reset();
            live_session_->FrameSetDrawn();
        }
    });
    connect(tcp_session_, &TcpSession::ConnectionFailed, this, [this] {
        playback_bar_->show();
        SetTitleSubject({}, false);
        lighting_panel_->SetOpenMaterialColoringsAvailable(false);
    });
    connect(tcp_session_, &TcpSession::Disconnected, this, [this] {
        playback_bar_->show();
        SetTitleSubject({}, false);
    });
}

void MainWindow::ConnectLiveSession() {
    // The run is offered once the first frame set is drawn completely (readiness gate).
    live_session_->SetWaitForDrawing(true);
    connect(playback_bar_, &PlaybackBar::StopRequested, live_session_, &LiveSession::Stop);
    connect(playback_bar_, &PlaybackBar::PacingRequested, live_session_, &LiveSession::SetPacing);
    connect(live_session_, &LiveSession::TracesWritten, this, &MainWindow::ShowLastRunTraces);
    connect(live_session_, &LiveSession::StateChanged, this, &MainWindow::UpdateLiveControls);
    connect(live_session_, &LiveSession::StateChanged, this, [this] { orchestration_->SetLocked(IsRunActive(live_session_->State())); });
    connect(live_session_, &LiveSession::ProgressChanged, playback_bar_, &PlaybackBar::SetLiveProgress);
    connect(live_session_, &LiveSession::SystemLoaded, this, [this](const QString& /*name*/, const bool has_visualizer) {
        live_has_visualizer_ = has_visualizer;
        bool sensor_data = false;
        for (const auto& stream : live_session_->Model().Streams()) {
            sensor_data = sensor_data || stream.type == osi::OsiMessageType::kSensorData;
        }
        sensors_panel_->Reset(sensor_data);
        ShowStreams();
        UpdateLiveControls();
    });
    connect(live_session_, &LiveSession::FrameChanged, this, [this](const data::Frame& /*frame*/) { ShowLiveFrameSet(); });
    connect(streams_panel_, &StreamsPanel::GroundTruthChosen, live_session_, &LiveSession::SetGroundTruthStream);
    connect(streams_panel_, &StreamsPanel::VisibilityChanged, live_session_, &LiveSession::SetStreamVisible);
}

void MainWindow::UpdateLiveControls() {
    if (!playback_bar_->IsLiveMode()) {
        return;
    }
    playback_bar_->SetLiveControls(live_session_->Commands());
    playback_bar_->SetPacing(live_session_->Pacing());
    statusBar()->showMessage(LiveStatusText());
}

QString MainWindow::LiveStatusText() const {
    QString text;
    switch (live_session_->State()) {
        case link::RunState::kNone:
            return {};
        case link::RunState::kStarting:
            text = tr("Starting the engine...");
            break;
        case link::RunState::kLoading:
            text = tr("Loading the system and initializing its FMUs...");
            break;
        case link::RunState::kPreparing:
            text = tr("Preparing the first frame...");
            break;
        case link::RunState::kReady:
            text = tr("Ready: press Play to run the simulation");
            break;
        case link::RunState::kRunning:
            text = tr("Running");
            break;
        case link::RunState::kPaused:
            text = tr("Paused");
            break;
        case link::RunState::kStopping:
            text = tr("Stopping...");
            break;
        case link::RunState::kFinished: {
            const auto result = live_session_->Result();
            if (result == cosim::RunResult::kFailed) {
                text = tr("The run failed; press Play to start a new run");
            } else if (result == cosim::RunResult::kInterrupted) {
                text = tr("Stopped; press Play to start a new run");
            } else {
                text = tr("Finished; press Play to start a new run");
            }
            break;
        }
        case link::RunState::kFailed:
            text = tr("The system could not be run");
            break;
        case link::RunState::kCrashed:
            text = live_session_->EndedOnPurpose() ? tr("Stopped; press Play to start a new run") : tr("The engine stopped unexpectedly; press Play to start a new run");
            break;
    }
    if (!live_has_visualizer_) {
        text += tr(" (no visualizer: the 3D view stays empty)");
    }
    return text;
}

void MainWindow::LeaveLiveMode() {
    live_session_->Close();
    if (playback_bar_->IsLiveMode()) {
        playback_bar_->SetLiveMode(false);
    }
}

bool MainWindow::ConfirmClosingLiveRun(const QString& question) {
    if (!live_session_->IsEngineActive()) {
        return true;
    }
    if (!confirmer_(tr("A simulation is running"), question)) {
        return false;
    }
    live_session_->Close();
    return true;
}

void MainWindow::ShowOpenSystemDialog() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Open System"), QString(), tr("Systems (*.ssd)"));
    if (!path.isEmpty()) {
        OpenSystem(path);
    }
}

void MainWindow::AwaitCompleteRender(const std::size_t index) {
    pending_tcp_frame_.reset();
    // A hidden or minimized view draws nothing; waiting for it would stall a client/server sender.
    if (!scene_view_->isVisible() || isMinimized()) {
        tcp_session_->AcknowledgeFrame(index);
        return;
    }
    pending_tcp_frame_ = PendingTcpFrame {scene_view_->ContentSerial(), index};
}

void MainWindow::ShowFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory) {
    const bool has_ground_truth = frame_set.ground_truth && frame_set.ground_truth->data && osi::GroundTruthOf(*frame_set.ground_truth->data) != nullptr;
    if (has_ground_truth) {
        // Opening another trace or connection shows the default view of the new scene; the camera mode stays.
        scene_view_->ShowFrameSet(frame_set, base_directory, new_scene_pending_);
        new_scene_pending_ = false;
    } else {
        scene_view_->Clear();
    }
    camera_frames_.clear();
    if (frame_set.streams.empty()) {
        UpdateCameraWindow();
        return;
    }
    // The sections of the left menu list the sensors of every shown stream, grouped by stream.
    visualization::DetectedObjectKinds detected_objects;
    bool has_other_sensor_output = false;
    std::vector<visualization::PointCloudId> point_clouds;
    for (const auto& stream : frame_set.streams) {
        if (!stream.frame.data) {
            continue;
        }
        const osi3::SensorData& data = *stream.frame.data;
        const visualization::DetectedObjectKinds kinds = visualization::DetectedObjectKindsOf(data);
        detected_objects.moving = detected_objects.moving || kinds.moving;
        detected_objects.stationary = detected_objects.stationary || kinds.stationary;
        has_other_sensor_output = has_other_sensor_output || visualization::HasCameraSensorViews(data);
        const std::vector<visualization::PointCloudId> ids = visualization::PointCloudIdsOf(data, stream.stream.producer);
        point_clouds.insert(point_clouds.end(), ids.begin(), ids.end());
        cameras_panel_->ShowCameras(stream.stream.producer, visualization::CameraSensorIds(data));
        camera_frames_[stream.stream.producer] = stream.frame.data;
    }
    detected_objects_panel_->ShowDetectedObjects(detected_objects);
    sensors_panel_->ShowSensors(point_clouds, has_other_sensor_output || detected_objects.moving || detected_objects.stationary);
    UpdateCameraWindow();
}

void MainWindow::ShowLiveFrameSet() {
    // Relative model references are resolved against the ground-truth source's scenario folder, as far as known.
    ShowFrameSet(live_session_->Model().Snapshot(), live_session_->ModelBaseDirectory());
    UpdateStreamAges();
    if (live_session_->State() == link::RunState::kPreparing) {
        AwaitCompleteLiveRender();
    }
}

bool MainWindow::ShowsGroundTruth() const {
    const data::FrameSet frame_set = live_session_->Model().Snapshot();
    return frame_set.ground_truth && frame_set.ground_truth->data && osi::GroundTruthOf(*frame_set.ground_truth->data) != nullptr;
}

void MainWindow::AwaitCompleteLiveRender() {
    // A hidden, minimized or broken view draws nothing, and without ground truth there is nothing to draw; waiting would
    // never offer the run.
    if (!scene_view_->isVisible() || isMinimized() || scene_view_->HasFailed() || !ShowsGroundTruth()) {
        pending_live_serial_.reset();
        live_session_->FrameSetDrawn();
        return;
    }
    pending_live_serial_ = scene_view_->ContentSerial();
}

void MainWindow::ShowStreams() {
    const data::DataModel& model = live_session_->Model();
    streams_panel_->SetStreams(model.Streams(), model.GroundTruthSource());
    UpdateStreamAges();
}

void MainWindow::UpdateStreamAges() {
    if (streams_panel_->StreamCount() < 2) {
        return;
    }
    const data::DataModel& model = live_session_->Model();
    std::map<data::StreamId, std::optional<std::int64_t>> ages;
    for (const auto& stream : model.Streams()) {
        ages[stream.id] = model.Age(stream.id);
    }
    streams_panel_->SetAges(ages);
}

void MainWindow::ConnectCameras() {
    connect(cameras_panel_, &CamerasPanel::ShownCamerasChanged, this, [this] {
        if (cameras_panel_->ShownCameras().empty()) {
            if (camera_image_window_ != nullptr) {
                camera_image_window_->hide();
            }
            decoded_camera_frames_.clear();
            return;
        }
        if (camera_image_window_ == nullptr) {
            camera_image_window_ = new CameraImageWindow(reporter_, this);
            // Closing the window hides the images of all cameras.
            connect(camera_image_window_, &CameraImageWindow::Closed, cameras_panel_, &CamerasPanel::HideAllImages);
        }
        const bool opening = camera_image_window_->isHidden();
        camera_image_window_->show();
        if (opening) {
            camera_image_window_->raise();
        }
        UpdateCameraWindow();
    });
}

void MainWindow::ResetCameras() {
    camera_frames_.clear();
    decoded_camera_frames_.clear();
    decoded_cameras_.clear();
    cameras_panel_->Reset();
    if (camera_image_window_ != nullptr) {
        camera_image_window_->Clear();
        camera_image_window_->hide();
    }
}

void MainWindow::UpdateCameraWindow() {
    // Only the shown cameras are decoded, and only while the window is open.
    if (camera_image_window_ == nullptr || camera_image_window_->isHidden()) {
        return;
    }
    if (camera_frames_.empty()) {
        camera_image_window_->Clear();
        decoded_camera_frames_.clear();
        return;
    }
    std::vector<visualization::CameraId> cameras = cameras_panel_->ShownCameraIds();
    if (camera_frames_ == decoded_camera_frames_ && cameras == decoded_cameras_) {
        return;
    }
    // The shown cameras of every stream, labeled by stream; cameras are ordered by stream.
    std::vector<visualization::CameraView> views;
    for (auto first = cameras.begin(); first != cameras.end();) {
        const std::string& stream = first->stream;
        const auto last = std::find_if(first, cameras.end(), [&stream](const visualization::CameraId& id) { return id.stream != stream; });
        const auto frame = camera_frames_.find(stream);
        if (frame != camera_frames_.end() && frame->second) {
            std::vector<std::uint64_t> sensor_ids;
            std::transform(first, last, std::back_inserter(sensor_ids), [](const visualization::CameraId& id) { return id.sensor_id; });
            for (auto& view : visualization::DecodeCameraViews(*frame->second, sensor_ids)) {
                view.stream = stream;
                if (view.problem) {
                    if (!stream.empty()) {
                        view.problem->source = stream + ": " + view.problem->source;
                    }
                    reporter_->Submit(*view.problem);
                }
                views.push_back(std::move(view));
            }
        }
        first = last;
    }
    camera_image_window_->ShowCameras(views);
    decoded_camera_frames_ = camera_frames_;
    decoded_cameras_ = std::move(cameras);
}

visualization::SceneVisibility MainWindow::CurrentVisibility() const {
    visualization::SceneVisibility visibility = visualizing_elements_panel_->Options();
    visibility.bounding_boxes = lighting_panel_->ShowBoundingBoxes();
    return visibility;
}

void MainWindow::ApplyVisibility() {
    const visualization::SceneVisibility visibility = CurrentVisibility();
    scene_view_->SetVisibility(visibility);
    if (settings_ != nullptr) {
        SaveSceneVisibility(*settings_, visibility);
    }
}

void MainWindow::ShowOpenTraceDialog() {
    if (!ConfirmClosingTcpConnection(tr("Do you want to disconnect and open a trace file?"))) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tr("Open OSI Trace"), QString(), tr("OSI traces (*.osi *.mcap)"));
    if (!path.isEmpty()) {
        OpenTrace(path);
    }
}

void MainWindow::ShowTcpConnectionDialog() {
    if (!ConfirmClosingLiveRun(tr("Do you want to stop the running simulation and set a TCP connection?"))) {
        return;
    }
    if (tcp_session_->IsActive()) {
        QMessageBox question(QMessageBox::Warning, tr("A TCP connection is already running"), tr("Do you want to disconnect and open the connection settings?"),
                             QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
        question.button(QMessageBox::No)->setText(tr("Disconnect only"));
        const int answer = question.exec();
        if (answer == QMessageBox::Cancel) {
            return;
        }
        DisconnectTcp();
        if (answer == QMessageBox::No) {
            return;
        }
    }
    TcpConnectionDialog dialog(this);
    dialog.SetSettings(last_tcp_settings_);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const net::TcpConnectionSettings settings = dialog.Settings();
    if (settings_ != nullptr) {
        SaveTcpConnectionSettings(*settings_, settings);
    }
    ConnectTcp(settings);
}

bool MainWindow::ConfirmClosingTcpConnection(const QString& question) { return !tcp_session_->IsActive() || confirmer_(tr("A TCP connection is already running"), question); }

std::optional<osi::OsiMessageType> MainWindow::AskMessageType(const QString& file_name) {
    QStringList items;
    for (const auto type : kMessageTypes) {
        items << QString::fromLatin1(osi::ToString(type).data());
    }
    // SensorData, the last type, is preselected.
    const QString item = item_chooser_(tr("OSI Message Type"), tr("The message type of %1 cannot be determined from its name. Select the type:").arg(file_name), items,
                                       static_cast<int>(items.size() - 1));
    const auto index = items.indexOf(item);
    if (item.isEmpty() || index < 0) {
        return std::nullopt;
    }
    return osi::MessageTypeFromName(item.toStdString());
}

}  // namespace vecosim::gui
