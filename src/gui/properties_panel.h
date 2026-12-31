// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_PROPERTIES_PANEL_H_
#define VECOSIM_GUI_PROPERTIES_PANEL_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QString>
#include <QWidget>

#include "editor/fmu_interface_cache.h"
#include "editor/system_problems.h"
#include "editor/system_view.h"
#include "gui/property_edit.h"
#include "ssp/ssd_document.h"

class QFormLayout;
class QLabel;
class QTreeWidget;

namespace vecosim::gui {

class ParameterTableView;
class ValidatedLineEdit;

/**
 * @brief The properties panel of the orchestration tab: what is selected on the canvas, edited in
 * place.
 *
 * - An FMU node: its name, the FMU file with Locate FMU... (and Update Node when the FMU's ports changed),
 *   what its model description says, the step size with its rate, problems, and its parameters
 *   (ParameterTableView) with the FMU's defaults; "Reading FMU..." until the interface is read.
 * - A trace writer: its name, output folder with Browse..., file format and the stream it records.
 * - The visualizer: its name, its inputs with their producers, the choice of the ground-truth source and Record
 *   All Visualized Streams.
 * - A connection: its output, input and message type.
 * - Nothing: the system settings of the SSD : name, start time, end time (empty: run until stopped), end type,
 *   pacing and the problems of the system itself (those of nodes and connections are listed with them;
 *   the summary of all is in the status bar).
 *
 * The rows are laid out like the sections of the Visualization tab's left menu (sidebar_form): right-aligned labels in
 * one label column of the same width in every view, the fields beside them.
 *
 * Every change is one edit handed to the edit handler (one undo step) after the signal that caused it has returned, so
 * the panel can be filled again from the edited document. Text is committed on Enter or focus loss; text that does not
 * fit is not committed and is marked (ValidatedLineEdit). Filling the panel again for the same subject keeps the field
 * that has the focus, with text the user has not committed yet.
 */
class PropertiesPanel : public QWidget {
    Q_OBJECT

   public:
    /// Columns of the table.
    enum Column : std::uint8_t {
        kNameColumn = 0,   ///< Parameter or input name.
        kValueColumn = 1,  ///< Value, or the producing output.
        kTypeColumn = 2,   ///< Type, or the message type.
    };

    /**
     * @brief Creates an empty panel.
     * @param parent Optional Qt parent.
     */
    explicit PropertiesPanel(QWidget* parent = nullptr);

    /**
     * @brief Sets the function that applies edits; without one, nothing can be edited.
     * @param handler The function.
     */
    void SetEditHandler(EditHandler handler);

    /**
     * @brief Sets the function that asks for paths (Browse..., Locate FMU...).
     * @param asker The function.
     */
    void SetPathAsker(PathAsker asker);

    /**
     * @brief Allows or forbids editing (not while a run is active).
     * @param editable Whether the system may be edited.
     */
    void SetEditable(bool editable);

    /// @return Whether the system may be edited.
    [[nodiscard]] bool IsEditable() const { return editable_; }

    /**
     * @brief Sets the folder of the SSD file, against which relative paths typed into fields are resolved.
     * @param directory The folder; empty for a system not saved yet.
     */
    void SetBaseDirectory(const std::filesystem::path& directory);

    /// @brief Shows nothing (no system is open).
    void Clear();

    /**
     * @brief Shows the system settings.
     * @param document The system.
     * @param path The SSD file; empty for a system not saved yet.
     * @param problems The system's problems.
     */
    void ShowSystem(const ssp::SsdDocument& document, const QString& path, const std::vector<editor::SystemProblem>& problems);

    /**
     * @brief Shows a component.
     * @param document The system.
     * @param component The component.
     * @param result The interface result of an FMU; none while it is being read; ignored for built-ins.
     * @param interfaces The interfaces read so far (message types of the visualizer's inputs).
     * @param problems The system's problems.
     */
    void ShowComponent(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const std::optional<editor::InterfaceResult>& result,
                       const editor::InterfaceMap& interfaces, const std::vector<editor::SystemProblem>& problems);

    /**
     * @brief Shows a connection.
     * @param document The system.
     * @param index Index into ssp::SsdDocument::connections.
     * @param interfaces The interfaces read so far.
     * @param problems The system's problems.
     */
    void ShowConnection(const ssp::SsdDocument& document, std::size_t index, const editor::InterfaceMap& interfaces, const std::vector<editor::SystemProblem>& problems);

    /// @return The title, e.g. the component name.
    [[nodiscard]] QString Title() const;

    /**
     * @brief Returns the value of a property row: the text of its label, field or choice; for a field with a note
     * beside it (the step size and its rate), the note.
     * @param label The row label, e.g. "Step size".
     * @return The value; empty if there is no such row.
     */
    [[nodiscard]] QString Property(const QString& label) const;

    /**
     * @brief Finds a field of the panel.
     * @param name The field's object name, e.g. "step_size", "component_name", "system_name", "start_time",
     * "stop_time", "output_folder".
     * @return The field; nullptr if not shown.
     */
    [[nodiscard]] ValidatedLineEdit* Field(const QString& name) const;

    /// @return The table shown: the parameters, or the visualizer's inputs.
    [[nodiscard]] QTreeWidget* Table() const;

    /// @return The parameters view.
    [[nodiscard]] ParameterTableView* Parameters() const { return parameters_; }

    /// @return The note above the table, e.g. "Reading FMU...".
    [[nodiscard]] QLabel* Note() const { return note_; }

   signals:
    /**
     * @brief "Locate FMU..." was chosen for an FMU component.
     * @param component The component.
     */
    void LocateFmuRequested(const QString& component);

    /**
     * @brief "Update Node" was chosen for an FMU component whose FMU has other ports than the node.
     * @param component The component.
     */
    void UpdateNodeRequested(const QString& component);

    /**
     * @brief "Record All Visualized Streams" was chosen on the visualizer.
     * @param visualizer The visualizer.
     */
    void RecordAllRequested(const QString& visualizer);

    /// An edit of a control other than a text field (a choice or a check box) was refused; fill the panel again.
    void EditRefused();

   private:
    /// The field that had the focus when the panel was filled again.
    struct FocusedField {
        QString subject;        ///< What was shown, e.g. "component:lidar".
        QString name;           ///< The field's object name.
        QString text;           ///< Its text.
        bool modified = false;  ///< Whether the user changed the text since it was set.
        int cursor = 0;         ///< The cursor position.
    };

    void Reset(const QString& title, const QString& subject);
    void RestoreFocus();
    void Commit(const DocumentEdit& edit, const QString& label, const QString& field = {});
    void AddProperty(const QString& label, const QString& value, const QString& tool_tip = {});
    void AddRow(const QString& label, QWidget* field);
    ValidatedLineEdit* AddField(const QString& label, const QString& name, const QString& text);
    void AddProblems(const std::vector<editor::SystemProblem>& problems);
    void AddSystemSettings(const ssp::SsdDocument& document);
    void AddNameField(const ssp::SsdComponent& component);
    void AddFmuRows(const ssp::SsdDocument& document, const ssp::SsdComponent& component, const std::optional<editor::InterfaceResult>& result);
    void AddStepSize(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface);
    void AddParallelExclusion(const ssp::SsdComponent& component);
    void AddTraceWriterRows(const ssp::SsdDocument& document, const ssp::SsdComponent& writer);
    void AddTracePlayerRows(const ssp::SsdDocument& document, const ssp::SsdComponent& player);
    void AddVisualizerRows(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const editor::InterfaceMap& interfaces);
    void ShowParameters(const ssp::SsdComponent& component, const fmi::FmuInterface* fmu_interface);
    void ShowVisualizerInputs(const ssp::SsdDocument& document, const ssp::SsdComponent& visualizer, const editor::InterfaceMap& interfaces);

    EditHandler edit_handler_;
    PathAsker path_asker_;
    bool editable_ = true;
    std::filesystem::path base_directory_;
    QString subject_;
    std::optional<FocusedField> focused_;

    QLabel* title_;
    QWidget* content_;  ///< The rows of the subject shown; replaced when the panel is filled again.
    QFormLayout* form_;
    QLabel* note_;
    QTreeWidget* inputs_;
    ParameterTableView* parameters_;
    QWidget* filler_;  ///< Takes the free space while no table is shown, so the properties stay at the top.
    /// Rows replaced while one of them may be in the middle of its own signal; deleted from the event loop, or with
    /// the panel.
    std::vector<std::unique_ptr<QWidget>> retired_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_PROPERTIES_PANEL_H_
