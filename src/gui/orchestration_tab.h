// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_ORCHESTRATION_TAB_H_
#define VECOSIM_GUI_ORCHESTRATION_TAB_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QList>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "cosim/system_model.h"
#include "editor/fmu_interface_cache.h"
#include "editor/system_editor.h"
#include "editor/system_layout.h"
#include "editor/system_problems.h"
#include "editor/system_view.h"
#include "gui/property_edit.h"
#include "gui/system_scene.h"
#include "report/reporter.h"
#include "ssp/ssd_document.h"

class QAction;
class QFrame;
class QLabel;
class QMenu;
class QSettings;

namespace vecosim::gui {

class LibraryPanel;
class ProblemsDialog;
class PropertiesPanel;
class SystemCanvasView;

/**
 * @brief The Orchestration tab: the library on the left, the canvas of the open system in the middle and
 * the properties of the selection on the right; the system is edited on the canvas.
 *
 * The open system is an editor::SystemEditor: every change is an edit of system_edits.h applied as one undo step.
 * The canvas asks for edits (moving nodes, dragging connections, its context menus); nodes are added
 * from the library (drag or double-click), with Add FMU... or by dropping `.fmu` files from the file manager.
 * An edit that cannot be made changes nothing and says why in the status bar (StatusMessage()).
 *
 * The geometry of the SSD is shown scaled by an editor::CanvasMapping chosen when the system is opened, and again as
 * nodes grow when their FMU interfaces arrive, until the first edit that writes positions (moving or adding nodes): from
 * then on it stays, so that the positions written with it keep their meaning and nothing jumps. Nodes that grow later may
 * overlap; the user moves them. Positions written back are scaled inversely.
 *
 * The FMU interfaces (message types, defaults, problems) are read on the worker thread of an editor::FmuInterfaceCache
 * and added as they arrive; an FMU that is added is read at once, so that its node has its ports. Problems
 * (editor::CollectProblems()) are state: badges and tooltips on the canvas, a summary (StatusText()) and the list of
 * Check Configuration; they are not pushed into the reporter while editing. Reading and saving the SSD report their problems to
 * the reporter.
 *
 * The properties panel edits the selection and the system settings in place; its edits go through the
 * same undo history. Recording adds ordinary trace writer nodes: Record on an output port, and Record
 * All Visualized Streams on the visualizer. An FMU whose ports changed is updated with Update Node, a missing one is
 * located again with Locate FMU....
 *
 * The tab owns the Run, Stop and Check Configuration actions, which its toolbar shows, the editing actions (Undo, Redo,
 * Delete, Rename, Select All), which the main window puts into its Edit menu, and the recording actions (Record Selected
 * Output, Record All Visualized Streams), which the canvas context menus show and the tab itself holds for their
 * shortcuts, so that these work only while the tab is shown: editing and recording actions are enabled while the tab is shown and no run is active, so that no shortcut
 * changes a system the user does not see. The zoom actions work only while the keyboard focus is in the tab. The keys
 * of the canvas itself (Tab, arrow keys, F, Escape) act only while it has the focus (SystemCanvasView); arrow key moves
 * of one key sequence are one undo step. While a text field has the focus, the editing actions act on its text as the field's own shortcuts do, and
 * Delete and Select All do nothing outside the canvas. While a run is active (SetLocked()), nothing can be edited, a
 * banner above the canvas says so and offers Stop.
 */
class OrchestrationTab : public QWidget {
    Q_OBJECT

   public:
    /// Asks the user for a text, e.g. a new name; returns no value if cancelled. Replaced in tests.
    using TextAsker = std::function<std::optional<QString>(const QString& title, const QString& label, const QString& text)>;

    /**
     * @brief Creates the tab without a system.
     * @param reporter Receives the problems of reading and saving SSDs.
     * @param parent Optional Qt parent.
     */
    explicit OrchestrationTab(std::shared_ptr<report::Reporter> reporter, QWidget* parent = nullptr);

    /// Stops reading FMU interfaces before the widgets go away.
    ~OrchestrationTab() override;
    OrchestrationTab(const OrchestrationTab&) = delete;
    OrchestrationTab(OrchestrationTab&&) = delete;
    OrchestrationTab& operator=(const OrchestrationTab&) = delete;
    OrchestrationTab& operator=(OrchestrationTab&&) = delete;

    /**
     * @brief Opens a system and shows it (ReadSystem(), then ShowSystem()); the engine is not involved. A modified
     * system is replaced without asking; the main window asks first.
     * @param path The SSD file.
     * @return False if the file cannot be read or has Errors, or while a run is active; the open system then stays.
     */
    bool OpenSystem(const QString& path);

    /**
     * @brief Reads an SSD; its problems go to the reporter. Changes nothing.
     * @param path The SSD file.
     * @return The system; null if the file cannot be read or has Errors.
     */
    [[nodiscard]] std::unique_ptr<editor::SystemEditor> ReadSystem(const QString& path) const;

    /**
     * @brief Shows a system, e.g. one read with ReadSystem(), and starts reading its FMU interfaces.
     * @param system The system; must not be null.
     * @return False while a run is active (SetLocked()): the system that runs stays shown.
     */
    bool ShowSystem(std::unique_ptr<editor::SystemEditor> system);

    /**
     * @brief Shows a new untitled empty system.
     * @return False while a run is active.
     */
    bool NewSystem();

    /**
     * @brief Saves the system to its file; problems go to the reporter.
     * @return False if there is no system, it is untitled (use SaveAs()) or it cannot be written.
     */
    bool Save();

    /**
     * @brief Saves the system to a new file, which becomes its file; problems go to the reporter, e.g. an FMU on
     * another drive, which cannot be referenced relative to the file.
     * @param path The SSD file.
     * @return False if there is no system or it cannot be written; file and state then stay as they were.
     */
    bool SaveAs(const QString& path);

    /// @return Whether a system is open.
    [[nodiscard]] bool HasSystem() const { return system_ != nullptr; }

    /// @return Whether the open system has changes that are not saved.
    [[nodiscard]] bool IsModified() const;

    /// @return Whether the open system has no file yet.
    [[nodiscard]] bool IsUntitled() const;

    /// @return The open SSD file; empty without a system or for an untitled one.
    [[nodiscard]] QString SystemPath() const;

    /// @return The name of the open system's file, or "Untitled"; empty without a system.
    [[nodiscard]] QString DisplayName() const;

    /// @return The open system's document; nullptr without one.
    [[nodiscard]] const ssp::SsdDocument* Document() const;

    /// @return The open system; nullptr without one.
    [[nodiscard]] const editor::SystemEditor* System() const { return system_.get(); }

    /// @return The scale of the open system's geometry on the canvas.
    [[nodiscard]] const editor::CanvasMapping& Mapping() const { return mapping_; }

    /// @return The current problems of the open system.
    [[nodiscard]] const std::vector<editor::SystemProblem>& Problems() const { return problems_; }

    /// @return Whether the interface of every FMU of the open system has been read (or found unreadable).
    [[nodiscard]] bool InterfacesComplete() const;

    /// @return "<file> - <summary>", e.g. "system.ssd - 1 error, 0 warnings"; empty without a system.
    [[nodiscard]] QString StatusText() const;

    /**
     * @brief Adds an FMU node; its interface is read at once. An FMU that cannot be read or used is added as
     * well and shows its Error. Adds the FMU to the library's recent FMUs. Creates an untitled system if none is open.
     * @param fmu The FMU file.
     * @param scene_position The node's top-left corner on the canvas.
     * @return False while a run is active.
     */
    bool AddFmu(const QString& fmu, const QPointF& scene_position);

    /**
     * @brief Adds a built-in node: a visualizer or a trace writer, whose output folder is the system folder's
     * "output" (none for an untitled system). Creates an untitled system if none is open.
     * @param kind kVisualizer or kTraceWriter.
     * @param scene_position The node's top-left corner on the canvas.
     * @return False while a run is active or if it cannot be added (a second visualizer).
     */
    bool AddBuiltIn(cosim::NodeKind kind, const QPointF& scene_position);

    /**
     * @brief Connects an output to an input; an occupied input gets the new connection instead.
     * @param from The output.
     * @param to The input.
     * @return False if the connection cannot be made (the reason goes to the status bar).
     */
    bool ConnectPorts(const cosim::PortRef& from, const cosim::PortRef& to);

    /**
     * @brief Moves nodes as one undo step.
     * @param positions New top-left corners on the canvas.
     * @param sizes Drawn sizes of the nodes.
     * @return False if nothing moved.
     */
    bool MoveNodes(const CanvasPositions& positions, const CanvasSizes& sizes);

    /**
     * @brief Moves the selected nodes by a distance (arrow keys); moves with the same sequence number and
     * the same selection form one undo step.
     * @param delta The distance on the canvas.
     * @param sequence Number of the key sequence (SystemCanvasView::MoveRequested()).
     * @return False if no node is selected or nothing moved.
     */
    bool MoveSelectedNodes(const QPointF& delta, int sequence);

    /**
     * @brief Records the selected output (Ctrl+R): the output of a selected connection, or the only
     * output of a selected node.
     * @return False if the selection names no single output or it cannot be recorded.
     */
    bool RecordSelectedOutput();

    /**
     * @brief Records every stream of the system's visualizer (Ctrl+Shift+R), as RecordVisualizedStreams().
     * @return False without a visualizer or if nothing was added.
     */
    bool RecordAllVisualizedStreams();

    /**
     * @brief Removes the selected nodes with their connections and the selected connections.
     * @return False if nothing is selected.
     */
    bool DeleteSelection();

    /**
     * @brief Renames a component; its connections follow.
     * @param from The current name.
     * @param to The new name.
     * @return False if the name is not allowed (the reason goes to the status bar).
     */
    bool RenameComponent(const std::string& from, const std::string& to);

    /// @brief Asks for a new name of the selected node (F2) and renames it.
    void RenameSelected();

    /**
     * @brief Makes a visualizer input the ground-truth source of the 3D view.
     * @param visualizer The visualizer.
     * @param input One of its inputs.
     * @return False if it cannot be chosen.
     */
    bool UseAsGroundTruth(const std::string& visualizer, const std::string& input);

    /**
     * @brief Removes the connections that start or end at a port.
     * @param component The component.
     * @param port The port.
     * @return False if the port has none.
     */
    bool DisconnectPort(const std::string& component, const std::string& port);

    /**
     * @brief Records an output with a new trace writer connected to it, placed right of the producer;
     * its output folder is the system folder's "output" (none for an untitled system).
     * @param component The producer.
     * @param port The output.
     * @return False if it cannot be recorded (the reason goes to the status bar).
     */
    bool RecordOutput(const std::string& component, const std::string& port);

    /**
     * @brief Records every stream the visualizer shows that is not recorded yet, with trace writers placed right of it.
     * @param visualizer The visualizer.
     * @return False if nothing was added.
     */
    bool RecordVisualizedStreams(const std::string& visualizer);

    /**
     * @brief Updates an FMU node to the ports of its FMU after the FMU changed; connections of removed ports
     * are removed.
     * @param component The FMU component.
     * @return False if the interface is not known or nothing changes.
     */
    bool UpdateNode(const std::string& component);

    /**
     * @brief Asks for the FMU file of a node (the path asker) and points the node to it.
     * @param component The FMU component.
     * @return False if cancelled or the file cannot be used.
     */
    bool LocateFmu(const std::string& component);

    /**
     * @brief Points an FMU node to another FMU file, whose interface is then read; ports stay until Update Node.
     * @param component The FMU component.
     * @param fmu The FMU file.
     * @return False if it cannot be set.
     */
    bool SetFmuFile(const std::string& component, const QString& fmu);

    /**
     * @brief Applies an edit of the properties panel as one undo step.
     * @param edit The edit.
     * @param label Text for the Undo menu entry.
     * @return Empty on success; otherwise why the edit cannot be made (also sent to the status bar).
     */
    QString ApplyPropertyEdit(const DocumentEdit& edit, const QString& label);

    /// @brief Reverts the last edit. @return False if there is nothing to undo.
    bool Undo();

    /// @brief Repeats the last reverted edit. @return False if there is nothing to redo.
    bool Redo();

    /// @return The last message sent with StatusMessage().
    [[nodiscard]] const QString& LastMessage() const { return last_message_; }

    /**
     * @brief Replaces the function that asks for a new name; QInputDialog by default.
     * @param asker The new function.
     */
    void SetTextAsker(TextAsker asker);

    /**
     * @brief Replaces the function that asks for files and folders (Locate FMU..., Browse...); native dialogs by default.
     * @param asker The new function.
     */
    void SetPathAsker(PathAsker asker);

    /**
     * @brief Locks or unlocks the tab for a run: shows or hides the banner, disables Run and editing and enables
     * Stop.
     * @param locked True while a run is active.
     */
    void SetLocked(bool locked);

    /// @return Whether a run is active.
    [[nodiscard]] bool IsLocked() const { return locked_; }

    /**
     * @brief Sets the settings that keep the recent FMUs of the library and lists them.
     * @param settings The settings, owned by the caller and alive as long as this tab; nullptr keeps them in memory.
     */
    void SetSettings(QSettings* settings);

    /**
     * @brief Lists the FMUs shipped with Vecosim in the library (hidden while empty).
     * @param fmus The FMU paths.
     */
    void SetBundledFmus(const QStringList& fmus);

    /**
     * @brief Adds an FMU to the library's recent FMUs and reads its interface for the tooltip.
     * @param path The FMU file.
     */
    void AddLibraryFmu(const QString& path);

    /// @return The recent FMUs, most recent first.
    [[nodiscard]] const QStringList& RecentFmus() const { return recent_fmus_; }

    /// @brief Reads changed FMUs again and lists the problems in the problems dialog (Check Configuration).
    void ShowProblems();

    /// @return Run (F5).
    [[nodiscard]] QAction* RunAction() const { return run_action_; }

    /// @return Stop (Shift+F5).
    [[nodiscard]] QAction* StopAction() const { return stop_action_; }

    /// @return Check Configuration, which lists the problems of the system.
    [[nodiscard]] QAction* CheckConfigurationAction() const { return check_configuration_action_; }

    /// @return Undo, with the edit in its text.
    [[nodiscard]] QAction* UndoAction() const { return undo_action_; }

    /// @return Redo, with the edit in its text.
    [[nodiscard]] QAction* RedoAction() const { return redo_action_; }

    /// @return Delete.
    [[nodiscard]] QAction* DeleteAction() const { return delete_action_; }

    /// @return Rename (F2).
    [[nodiscard]] QAction* RenameAction() const { return rename_action_; }

    /// @return Select All.
    [[nodiscard]] QAction* SelectAllAction() const { return select_all_action_; }

    /// @return Record Selected Output (Ctrl+R).
    [[nodiscard]] QAction* RecordOutputAction() const { return record_output_action_; }

    /// @return Record All Visualized Streams (Ctrl+Shift+R).
    [[nodiscard]] QAction* RecordAllAction() const { return record_all_action_; }

    /// @return Zoom In, Zoom Out and Actual Size of the canvas, which work while the tab has the keyboard focus.
    [[nodiscard]] QList<QAction*> ZoomActions() const { return {zoom_in_action_, zoom_out_action_, actual_size_action_}; }

    /// @return The canvas scene.
    [[nodiscard]] SystemScene* Scene() const { return scene_; }

    /// @return The canvas view.
    [[nodiscard]] SystemCanvasView* View() const { return view_; }

    /// @return The properties panel.
    [[nodiscard]] PropertiesPanel* Properties() const { return properties_; }

    /// @return The library panel.
    [[nodiscard]] LibraryPanel* Library() const { return library_; }

    /// @return The banner shown while a run is active.
    [[nodiscard]] QFrame* LockBanner() const { return banner_; }

    /// @return The problems dialog; nullptr until ShowProblems() was called.
    [[nodiscard]] ProblemsDialog* GetProblemsDialog() const { return problems_dialog_; }

   signals:
    /// Run was triggered for the open system.
    void RunRequested();
    /// Stop was triggered.
    void StopRequested();
    /// The open system or its problems changed; StatusText() has the new summary.
    void ProblemsChanged();
    /// Another system was shown, the system was edited, saved or got a file: name and modified state may differ.
    void DocumentChanged();
    /**
     * @brief A message for the status bar, e.g. why an edit cannot be made.
     * @param message The message; empty to clear it.
     */
    void StatusMessage(const QString& message);

   protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

   private:
    using Edit = std::function<ssp::SsdDocument(const ssp::SsdDocument&)>;

    /// What an editing action does to a text field that has the focus.
    enum class TextCommand : std::uint8_t { kUndo, kRedo, kDelete, kSelectAll };

    bool ApplyEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key = std::nullopt);
    bool ApplyGeometryEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key = std::nullopt);
    std::optional<QString> TryEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key = std::nullopt);
    [[nodiscard]] std::optional<cosim::PortRef> SelectedOutput() const;
    [[nodiscard]] const ssp::SsdComponent* VisualizerComponent() const;
    static bool ForwardToTextField(TextCommand command);
    [[nodiscard]] bool FocusOutsideCanvas() const;
    void AddNodeActions(QMenu& menu, const std::string& name);
    void AddPortActions(QMenu& menu, const CanvasTarget& target);
    [[nodiscard]] QPointF RightOf(const std::string& component) const;
    void AfterChange();
    void ShowMessage(const QString& message);
    void EnsureSystem();
    void CreateActions();
    void OnInterfaceRead(const std::string& fmu, const editor::InterfaceResult& result);
    void OnLibraryEntry(const QString& entry, const QPointF& scene_position);
    void ShowContextMenu(const CanvasTarget& target, const QPoint& screen_position, const QPointF& scene_position);
    void RequestInterfaces();
    void Refresh();
    void UpdateProperties();
    void UpdateActions();
    void FitWhenShown();
    void ShowAddFmuDialog(const QPointF& scene_position);
    [[nodiscard]] QPointF FreePosition(const QPointF& scene_position) const;
    [[nodiscard]] QPointF NewNodePosition() const;
    [[nodiscard]] editor::InterfaceMap Interfaces() const;
    [[nodiscard]] std::string OutputFolder() const;

    std::shared_ptr<report::Reporter> reporter_;
    QSettings* settings_ = nullptr;
    std::unique_ptr<editor::SystemEditor> system_;
    editor::CanvasMapping mapping_;
    editor::InterfaceResults results_;
    std::vector<editor::SystemProblem> problems_;
    QStringList recent_fmus_;
    QString last_message_;
    TextAsker text_asker_;
    PathAsker path_asker_;
    bool locked_ = false;
    bool geometry_edited_ = false;  ///< An edit wrote positions with mapping_, which therefore stays (see the class comment).
    bool fit_pending_ = false;

    SystemScene* scene_;
    SystemCanvasView* view_;
    PropertiesPanel* properties_;
    LibraryPanel* library_;
    QFrame* banner_;
    QAction* run_action_;
    QAction* stop_action_;
    QAction* check_configuration_action_;
    QAction* undo_action_ = nullptr;
    QAction* redo_action_ = nullptr;
    QAction* delete_action_ = nullptr;
    QAction* rename_action_ = nullptr;
    QAction* select_all_action_ = nullptr;
    QAction* record_output_action_ = nullptr;
    QAction* record_all_action_ = nullptr;
    QAction* zoom_in_action_ = nullptr;
    QAction* zoom_out_action_ = nullptr;
    QAction* actual_size_action_ = nullptr;
    ProblemsDialog* problems_dialog_ = nullptr;  ///< Created when first shown, then reused.
    /// Last member: destroyed first, so no interface callback runs while the members it uses go away.
    std::unique_ptr<editor::FmuInterfaceCache> cache_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_ORCHESTRATION_TAB_H_
