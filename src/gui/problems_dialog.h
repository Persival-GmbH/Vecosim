// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_PROBLEMS_DIALOG_H_
#define VECOSIM_GUI_PROBLEMS_DIALOG_H_

#include <cstdint>
#include <vector>

#include <QDialog>

#include "editor/system_problems.h"

class QLabel;
class QTreeWidget;

namespace vecosim::gui {

/**
 * @brief Lists the problems of the open system (Check Configuration in the Orchestration tab): severity, where, what and how to
 * fix it. Non-modal, so it can stay open next to the canvas.
 */
class ProblemsDialog : public QDialog {
    Q_OBJECT

   public:
    /// Columns of the list.
    enum Column : std::uint8_t {
        kSeverityColumn = 0,  ///< Error, Warning or Info.
        kWhereColumn = 1,     ///< Component, connection or file.
        kProblemColumn = 2,   ///< The message.
        kHintColumn = 3,      ///< How to fix it.
    };

    /**
     * @brief Creates the dialog.
     * @param parent Optional Qt parent.
     */
    explicit ProblemsDialog(QWidget* parent = nullptr);

    /**
     * @brief Shows problems.
     * @param problems The problems; empty shows "No problems found".
     */
    void SetProblems(const std::vector<editor::SystemProblem>& problems);

    /// @return The list of problems.
    [[nodiscard]] QTreeWidget* List() const { return list_; }

    /// @return The summary above the list.
    [[nodiscard]] QLabel* Summary() const { return summary_; }

   protected:
    void changeEvent(QEvent* event) override;

   private:
    void Recolor();

    QLabel* summary_;
    QTreeWidget* list_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_PROBLEMS_DIALOG_H_
