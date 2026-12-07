// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_PARAMETER_TABLE_VIEW_H_
#define VECOSIM_GUI_PARAMETER_TABLE_VIEW_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>
#include <QWidget>

#include "editor/parameter_table.h"
#include "editor/property_values.h"
#include "gui/property_edit.h"

class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vecosim::gui {

/**
 * @brief The editable parameters of a component in the properties panel: a table with name,
 * value and type, a filter field, and Reset and Browse... for the current row.
 *
 * Whether a String parameter is a path is decided automatically, without a switch (editor::ParameterRow::is_path): a
 * `vc:Path` annotation of the file, the FMU's path guess (fmi::LooksLikePathParameter()) or a built-in's path
 * parameter. A path is entered relative to the system folder or absolute and is saved relative to the system file with
 * its `vc:Path`; Browse... makes any String value a path.
 *
 * Defaults of the FMU are greyed, values set in the SSD bold, values the FMU does not know in the warning color.
 * A value is edited in place (double-click, F2 or typing) and committed on Enter or focus loss
 * (editor::CommitParameterText()); text that does not fit the type is not committed and is shown in the error color with
 * the reason (ValidatedLineEdit). Booleans are check boxes. Reset removes the value from the SSD, so that the FMU's
 * default applies. Every change is handed to the commit function as one edit.
 */
class ParameterTableView : public QWidget {
    Q_OBJECT

   public:
    /// Columns of the table.
    enum Column : std::uint8_t {
        kNameColumn = 0,   ///< Parameter or input name.
        kValueColumn = 1,  ///< Value, or the producing output.
        kTypeColumn = 2,   ///< Type, or the message type.
    };

    /// Commits an edit; called after the signal that caused it has returned.
    using Committer = std::function<void(const DocumentEdit& edit, const QString& label)>;

    /**
     * @brief Creates an empty view.
     * @param parent Optional Qt parent.
     */
    explicit ParameterTableView(QWidget* parent = nullptr);

    /**
     * @brief Sets the function that commits edits.
     * @param committer The function.
     */
    void SetCommitter(Committer committer);

    /**
     * @brief Sets the function that asks for a path (Browse...).
     * @param asker The function.
     */
    void SetPathAsker(PathAsker asker);

    /**
     * @brief Shows the parameters of a component; the filter text stays.
     * @param component The component name.
     * @param rows The rows (editor::ParameterRows()).
     * @param base_directory The folder of the SSD file, for relative paths; empty for an untitled system.
     */
    void SetRows(const std::string& component, std::vector<editor::ParameterRow> rows, const std::filesystem::path& base_directory);

    /**
     * @brief Allows or forbids editing (not while a run is active).
     * @param editable Whether values may be changed.
     */
    void SetEditable(bool editable);

    /**
     * @brief Commits a text for a parameter as if typed into its value field (editor::CommitParameterText()).
     * @param name The parameter name.
     * @param text The text.
     * @return Why it is not committed if it does not fit; empty otherwise.
     */
    QString CommitText(const std::string& name, const QString& text);

    /**
     * @brief Checks a text for a parameter's value field.
     * @param name The parameter name.
     * @param text The text.
     * @return Why it does not fit; empty if it does.
     */
    [[nodiscard]] QString CheckText(const std::string& name, const QString& text) const;

    /// @return The table.
    [[nodiscard]] QTreeWidget* Table() const { return table_; }

    /// @return The filter field.
    [[nodiscard]] QLineEdit* Filter() const { return filter_; }

    /// @return Reset (or Remove for a value the FMU does not know) of the current row.
    [[nodiscard]] QPushButton* ResetButton() const { return reset_; }

    /// @return Browse... of the current row, for String values.
    [[nodiscard]] QPushButton* BrowseButton() const { return browse_; }

    /**
     * @brief Finds the row of a parameter.
     * @param name The parameter name.
     * @return The row; nullptr if there is none.
     */
    [[nodiscard]] QTreeWidgetItem* Item(const std::string& name) const;

   protected:
    void changeEvent(QEvent* event) override;

   private:
    void OnItemChanged(QTreeWidgetItem* item, int column);
    void ResetCurrent();
    void BrowseCurrent();
    void Commit(const editor::ParameterRow& row, const editor::ParameterCommit& commit);
    void ApplyFilter();
    void UpdateButtons();
    void Recolor();
    [[nodiscard]] const editor::ParameterRow* RowOf(const QTreeWidgetItem* item) const;

    Committer committer_;
    PathAsker path_asker_;
    std::string component_;
    std::vector<editor::ParameterRow> rows_;
    std::filesystem::path base_directory_;
    bool editable_ = true;
    bool filling_ = false;  ///< Set while the table is filled, so that item changes are not edits.
    QLineEdit* filter_;
    QTreeWidget* table_;
    QPushButton* reset_;
    QPushButton* browse_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_PARAMETER_TABLE_VIEW_H_
