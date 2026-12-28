// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_MAIN_WINDOW_H_
#define VECOSIM_GUI_MAIN_WINDOW_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QMainWindow>
#include <QStringList>

#include "data/data_model.h"
#include "gui/shortcuts_dialog.h"
#include "net/tcp_connection_settings.h"
#include "osi/osi_message_type.h"
#include "platform/example_systems.h"
#include "report/reporter.h"
#include "visualization/camera_image.h"
#include "visualization/render_options.h"
#include "visualization/scene_visibility.h"
#include "visualization/warning_options.h"

class QLabel;
class QMenu;
class QSettings;
class QTabWidget;
class QToolButton;
class QUrl;

namespace vecosim::gui {

class AboutDialog;
class CameraImageWindow;
class CamerasPanel;
class DetectedObjectsPanel;
class ExampleSystemsMenu;
class LightingPanel;
class OrchestrationTab;
class SensorsPanel;
class StreamsPanel;
class ViewOptionsPanel;
class VisualizingElementsPanel;
class PlaybackBar;
class SettingsDialog;
class SceneView;
class LiveSession;
class TcpSession;
class TraceSession;

/**
 * @brief The single main window of Vecosim with the 3D view and the playback controls.
 *
 * OSI traces are opened from the File menu, by drag & drop or from the command line and shown directly.
 * Alternatively, an OSI stream is received over TCP; then the playback controls are hidden.
 * Either a trace or a TCP connection is shown, never both.
 *
 * The left viewport menu lists the view options, the lighting, the visualized ground truth elements and one
 * section per sensor for its detections or reflections and one section per camera; the sensor and
 * camera sections are filled from the shown frames and emptied when another trace or connection is opened.
 *
 * Checking "Show image" of a camera opens the separate camera image window; unchecking the last camera closes
 * it, and closing it unchecks all cameras. The window shows the cameras of the current frame.
 *
 * The central widget has two tabs: Orchestration with the open system (OrchestrationTab) and Visualization with
 * the 3D view. Opening a trace or a TCP connection selects Visualization; opening a system (`.ssd`) from the File
 * menu, by drag & drop or from the command line selects Orchestration and shows it without starting the
 * engine. Run (F5, also on the Orchestration toolbar) refuses a system with Errors, otherwise selects
 * Visualization and runs the saved file live in the engine process at once; the playback bar then pauses,
 * steps and stops it, the 3D view shows the visualizer's ground-truth source, and the Orchestration tab is
 * locked until the run ends. The status bar summarizes the open system's problems. A trace, a TCP connection and a live system are never shown together:
 * while an engine runs, opening something else or closing the window asks first and then ends the engine, without waiting for it (a hanging engine is killed after the stop
 * timeout). The menu bar has File, Edit and Help only: the playback actions keep their shortcuts on the 3D view and the playback bar (PlaybackBar), Run and Stop on the
 * window. After a run, the traces it wrote are listed under File > Traces of the Last Run and in the status bar's "Open Trace" menu, which open one of them.
 *
 * The File menu handles systems: New System, Open..., Open Recent, Save and Save As...; the title shows
 * the system's file with the modified marker, and New, Open, closing and quitting ask to save changes (Save / Discard /
 * Cancel). Run asks to save changes first and runs only the saved file. The Edit menu holds the editing
 * actions of the Orchestration tab.
 *
 * The Help menu opens the example trace, an example system (as a writable copy in the temporary folder),
 * the log folder and the About dialog.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

   public:
    /// Opens a URL, e.g. a folder in the platform's file manager; returns false if that failed.
    using UrlOpener = std::function<bool(const QUrl&)>;

    /// Asks the user a yes/cancel question; returns true for yes. Replaced in tests.
    using Confirmer = std::function<bool(const QString& title, const QString& question)>;

    /// The answer to "Save changes?".
    enum class SaveChoice : std::uint8_t {
        kSave,     ///< Save, then go on.
        kDiscard,  ///< Go on without saving.
        kCancel,   ///< Do not go on.
    };

    /// Asks whether to save the changes of the open system first (Save / Discard / Cancel). Replaced in tests.
    using SavePrompter = std::function<SaveChoice(const QString& title, const QString& question)>;

    /// Asks for the file to save a system to; returns an empty text if cancelled. Replaced in tests.
    using FileChooser = std::function<QString(const QString& caption, const QString& suggested)>;

    /// Asks which item of a list to use (e.g. the channel of an MCAP trace), starting with the item at index `current`;
    /// returns the chosen item, or an empty text if cancelled. Replaced in tests.
    using ItemChooser = std::function<QString(const QString& title, const QString& label, const QStringList& items, int current)>;

    /// The answer to "Replace the existing copy of the example?".
    enum class ExampleCopyChoice : std::uint8_t {
        kReplace,  ///< Copy the example again, overwriting the copy's files.
        kKeep,     ///< Open the existing copy unchanged.
        kCancel,   ///< Open nothing.
    };

    /// Asks whether to replace an existing copy of an example system (Yes / No / Cancel). Replaced in tests.
    using ExampleCopyPrompter = std::function<ExampleCopyChoice(const QString& title, const QString& question)>;

    /**
     * @brief Creates the main window.
     * @param reporter Receives all problems.
     * @param settings Persistent settings the lighting options and the settings window are loaded from and saved to;
     * nullptr to start with the defaults and save nothing (e.g. for automated screenshots). Must outlive the window.
     * @param parent Optional Qt parent.
     */
    explicit MainWindow(std::shared_ptr<report::Reporter> reporter, QSettings* settings = nullptr, QWidget* parent = nullptr);

    /**
     * @brief Opens an OSI trace. For a binary trace (.osi), the message type is taken from the file name; if the name
     * does not follow the OSI naming convention, the user is asked. For a multi channel trace (.mcap), the type comes
     * from the channel; if the file has several GroundTruth, SensorView or SensorData channels, the user is asked which
     * one to show (ItemChooser). While a system runs, the user is asked first.
     * @param path Path of the trace file.
     */
    void OpenTrace(const QString& path);

    /**
     * @brief Opens an OSI trace with a known message type.
     * @param path Path of the trace file.
     * @param type Message type of the trace (of the channel, for .mcap).
     * @param channel Topic of the channel of an .mcap file; empty: its only OSI channel. Unused for .osi.
     */
    void OpenTrace(const QString& path, osi::OsiMessageType type, const QString& channel = QString());

    /**
     * @brief Closes the trace and connects to a TCP sender; replaces a running connection.
     * @param settings Address, port, message type and pattern.
     */
    void ConnectTcp(const net::TcpConnectionSettings& settings);

    /// @brief Closes the TCP connection, if any. The last received frame stays visible.
    void DisconnectTcp();

    /// How RunSystem() starts the run.
    enum class RunStart : std::uint8_t {
        kRun,     ///< Run at once (Run, F5).
        kPaused,  ///< Wait at the start time for Play, with the first frame set drawn (e.g. for tests and demos).
    };

    /**
     * @brief Opens a system in the Orchestration tab and selects it, without starting the engine.
     * A modified system asks to be saved first (Save / Discard / Cancel). While a system runs, the user is asked
     * first, and the run is ended; a trace or TCP connection stays shown. The file is added to Open Recent.
     * @param path Path of the SSD file.
     * @return False if the user cancelled or the file cannot be opened (reported).
     */
    bool OpenSystem(const QString& path);

    /**
     * @brief Shows a new untitled empty system in the Orchestration tab; a modified system asks to be saved first.
     * Refused while a system runs.
     * @return False if the user cancelled or a run is active.
     */
    bool NewSystem();

    /**
     * @brief Saves the open system to its file, or asks for one if it has none (Save As). Problems are reported.
     * @return False if there is no system, the user cancelled or it cannot be written.
     */
    bool SaveSystem();

    /**
     * @brief Saves the open system to another file; relative paths are written relative to it.
     * @param path The SSD file; empty to ask for one (FileChooser). A name without the suffix `.ssd` gets it.
     * @return False if there is no system, the user cancelled or it cannot be written (reported).
     */
    bool SaveSystemAs(const QString& path = {});

    /**
     * @brief Runs the open system's saved file in the engine process and selects the Visualization tab.
     * A system with changes that are not saved, or without file, asks "Save changes before running?" and runs only once
     * it is saved. Refused while a run is active, and for a system with Errors, which are reported.
     * While the FMU interfaces are still being read, the run waits for them, as their problems may
     * refuse it. Closes a trace or a TCP connection (after asking, if one is connected).
     * @param start Whether the run starts at once or waits for Play.
     * @return True if the engine was started, or the run waits for the FMU interfaces.
     */
    bool RunSystem(RunStart start = RunStart::kRun);

    /// @return The Orchestration tab.
    [[nodiscard]] OrchestrationTab* GetOrchestrationTab() const { return orchestration_; }

    /// @return Whether the Orchestration tab is the current tab.
    [[nodiscard]] bool ShowsOrchestration() const;

    /// @return The live session that runs systems.
    [[nodiscard]] LiveSession* GetLiveSession() const;

    /**
     * @brief Sets the session log; the engine logs of the runs are written next to it.
     * @param session_log The GUI's session log; empty if none is written.
     */
    void SetSessionLog(const std::filesystem::path& session_log);

    /**
     * @brief Replaces the function that asks the user to confirm, e.g. ending a running system; a message box by default.
     * @param confirmer The new function.
     */
    void SetConfirmer(Confirmer confirmer);

    /**
     * @brief Replaces the function that asks whether to save changes; a message box by default.
     * @param prompter The new function.
     */
    void SetSavePrompter(SavePrompter prompter);

    /**
     * @brief Replaces the function that asks for a file to save to; the native file dialog by default.
     * @param chooser The new function.
     */
    void SetSaveFileChooser(FileChooser chooser);

    /**
     * @brief Replaces the function that asks to choose an item of a list; a QInputDialog by default.
     * @param chooser The new function.
     */
    void SetItemChooser(ItemChooser chooser);

    /// @return The systems listed under File > Open Recent, most recent first.
    [[nodiscard]] const QStringList& RecentSystems() const { return recent_systems_; }

    /// @return The 3D view.
    [[nodiscard]] SceneView* GetSceneView() const;

    /// @return The trace session.
    [[nodiscard]] TraceSession* GetTraceSession() const;

    /// @return The TCP session.
    [[nodiscard]] TcpSession* GetTcpSession() const;

    /// @brief Opens the settings window, or raises it if it is already open.
    void ShowSettings();

    /**
     * @brief Sets the folder "Open Log Folder" opens.
     * @param directory The folder of the log files; empty if none is known.
     */
    void SetLogDirectory(const std::filesystem::path& directory);

    /**
     * @brief Sets the trace "Open Example Trace" opens.
     * @param path The example trace; empty if it was not found.
     */
    void SetExampleTrace(const std::filesystem::path& path);

    /**
     * @brief Replaces the function that opens the log folder and the online help; QDesktopServices::openUrl by default
     * (e.g. for tests).
     * @param opener The new function.
     */
    void SetUrlOpener(UrlOpener opener);

    /// @brief Opens the log folder in the platform's file manager, creating it if needed. Problems are reported.
    void OpenLogFolder();

    /**
     * @brief Opens a web page, e.g. of the online documentation, in the default web browser. Problems are reported.
     * @param url The address of the page.
     */
    void OpenWebPage(const QUrl& url);

    /// @brief Opens the example trace; a missing example trace is reported.
    void OpenExampleTrace();

    /**
     * @brief Lists the example systems under Help > Open Example System.
     * @param examples The examples, usually platform::FindExampleSystems().
     */
    void SetExampleSystems(std::vector<platform::ExampleSystem> examples);

    /**
     * @brief Sets the folder below which the examples are copied (`<folder>/vecosim-examples/<name>`);
     * QStandardPaths::TempLocation by default.
     * @param directory The folder.
     */
    void SetExampleCopyRoot(const std::filesystem::path& directory);

    /**
     * @brief Replaces the function that asks whether to replace an existing copy of an example; a message box by default.
     * @param prompter The new function.
     */
    void SetExampleCopyPrompter(ExampleCopyPrompter prompter);

    /**
     * @brief Opens an example system: copies it into `<copy root>/vecosim-examples/<name>`
     * with its paths rewritten as by Save As, so the copy still uses the installed FMUs, scenario and 3D models, and
     * opens the copy like OpenSystem(). An existing copy is kept unless the user agrees to replace it. Problems are
     * reported.
     * @param example The example.
     * @return False if the user cancelled, the copy failed or the copy cannot be opened.
     */
    bool OpenExampleSystem(const platform::ExampleSystem& example);

    /// @brief Opens the About dialog, or raises it if it is already open.
    void ShowAbout();

    /**
     * @brief Collects the keyboard shortcuts for the overview: those of the File and Edit menus, the playback
     * actions, the simulation and recording actions and the zoom actions, read from the actions so that the list cannot
     * drift from them, and the keys the canvas and the 3D view handle themselves, which are listed by hand.
     * @return The groups, in the order shown.
     */
    [[nodiscard]] std::vector<ShortcutGroup> ShortcutGroups() const;

    /// @brief Opens the overview of the keyboard shortcuts (Help > Keyboard Shortcuts), or raises it.
    void ShowShortcuts();

    /// @return The shortcut overview; nullptr until ShowShortcuts() was called.
    [[nodiscard]] ShortcutsDialog* GetShortcutsDialog() const { return shortcuts_dialog_; }

    /// @return The traces written by the last live run, as listed in the menus.
    [[nodiscard]] const QStringList& LastRunTraces() const { return last_run_traces_; }

   protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

   private:
    void CreateMenus();
    void ShowLastRunTraces(const QStringList& traces);
    void LoadSettings();
    void ConnectSession();
    void ConnectTcpSession();
    void ConnectLiveSession();
    void UpdateLiveControls();
    [[nodiscard]] QString LiveStatusText() const;
    void LeaveLiveMode();
    bool ConfirmClosingLiveRun(const QString& question);
    void ShowOpenSystemDialog();
    bool MaybeSaveChanges(const QString& question);
    bool SaveBeforeRunning();
    void AddRecentSystem(const QString& path);
    void FillRecentSystemsMenu();
    void SetTitleSubject(const QString& subject, bool system);
    void UpdateTitle();
    void StartLiveRun(const QString& path, bool run_at_once);
    void ShowVisualization();
    void UpdateSystemStatus();
    void ShowFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory);
    void ShowLiveFrameSet();
    void AwaitCompleteLiveRender();
    [[nodiscard]] bool ShowsGroundTruth() const;
    void ShowStreams();
    void UpdateStreamAges();
    void ConnectViewOptions();
    void ConnectSensors();
    void ConnectDetectedObjects();
    void ConnectCameras();
    void ResetCameras();
    void UpdateCameraWindow();
    void AwaitCompleteRender(std::size_t index);
    void ShowOpenTraceDialog();
    void ShowTcpConnectionDialog();
    bool ConfirmClosingTcpConnection(const QString& question);
    [[nodiscard]] visualization::SceneVisibility CurrentVisibility() const;
    void ApplyVisibility();
    std::optional<osi::OsiMessageType> AskMessageType(const QString& file_name);
    void OpenMcapTrace(const QString& path);

    std::shared_ptr<report::Reporter> reporter_;
    QSettings* settings_;
    TraceSession* session_;
    TcpSession* tcp_session_;
    LiveSession* live_session_;
    SceneView* scene_view_;
    PlaybackBar* playback_bar_;
    ViewOptionsPanel* view_options_panel_;
    LightingPanel* lighting_panel_;
    VisualizingElementsPanel* visualizing_elements_panel_;
    DetectedObjectsPanel* detected_objects_panel_;
    SensorsPanel* sensors_panel_;
    CamerasPanel* cameras_panel_;
    CameraImageWindow* camera_image_window_ = nullptr;  ///< Created when first opened, then hidden and reused.
    StreamsPanel* streams_panel_;
    OrchestrationTab* orchestration_;
    QTabWidget* tabs_ = nullptr;           ///< Orchestration and Visualization.
    QWidget* visualization_ = nullptr;     ///< The Visualization tab.
    QLabel* system_status_ = nullptr;      ///< The open system's problem summary in the status bar.
    std::optional<RunStart> pending_run_;  ///< A run that waits for the FMU interfaces of the open system.
    /// The frames whose cameras the camera image window shows, per stream (visualization::CameraId::stream).
    std::map<std::string, std::shared_ptr<const osi3::SensorData>> camera_frames_;
    /// The frames and cameras last decoded for the camera image window, so that unchanged frames are not decoded again.
    std::map<std::string, std::shared_ptr<const osi3::SensorData>> decoded_camera_frames_;
    std::vector<visualization::CameraId> decoded_cameras_;
    /// The content serial of the scene view that completes the live session's first frame set (readiness gate).
    std::optional<quint64> pending_live_serial_;
    SettingsDialog* settings_dialog_ = nullptr;    ///< Created when first opened, then hidden and reused.
    ShortcutsDialog* shortcuts_dialog_ = nullptr;  ///< Built anew each time it is opened, so it shows the current shortcuts.
    AboutDialog* about_dialog_ = nullptr;          ///< Created when first opened, then hidden and reused.
    std::filesystem::path log_directory_;
    std::filesystem::path example_trace_;
    std::filesystem::path example_copy_root_;             ///< The examples are copied below it.
    ExampleSystemsMenu* example_systems_menu_ = nullptr;  ///< Help > Open Example System.
    ExampleCopyPrompter example_copy_prompter_;
    UrlOpener url_opener_;
    Confirmer confirmer_;
    SavePrompter save_prompter_;
    FileChooser save_file_chooser_;
    ItemChooser item_chooser_;
    QStringList recent_systems_;            ///< File > Open Recent.
    QMenu* recent_systems_menu_ = nullptr;  ///< File > Open Recent.
    QString title_subject_;                 ///< What the window title names: a system, trace or connection; empty for none.
    bool title_shows_system_ = false;       ///< Whether the title names the open system, so that it shows its modified marker.
    visualization::RenderOptions render_options_;
    visualization::WarningOptions warning_options_;
    /// True after a trace was opened or a connection started until its first frame with a ground truth is shown, which
    /// resets the camera to the new scene.
    bool new_scene_pending_ = false;
    std::filesystem::path trace_directory_;
    bool live_has_visualizer_ = true;               ///< Whether the open system has a visualizer; without one the view stays empty.
    net::TcpConnectionSettings last_tcp_settings_;  ///< Shown when the TCP connection dialog opens.
    QStringList last_run_traces_;                   ///< The traces written by the last live run.
    QMenu* traces_menu_ = nullptr;                  ///< File > Traces of the Last Run; also the menu of traces_button_.
    QToolButton* traces_button_ = nullptr;          ///< "Open Trace" in the status bar, shown while traces are listed.

    /// A TCP frame shown in the 3D view whose complete rendering is awaited (client/server lockstep).
    struct PendingTcpFrame {
        quint64 content_serial = 0;  ///< SceneView::ContentSerial() of the frame.
        std::size_t index = 0;       ///< data::Frame::index of the frame.
    };

    std::optional<PendingTcpFrame> pending_tcp_frame_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_MAIN_WINDOW_H_
