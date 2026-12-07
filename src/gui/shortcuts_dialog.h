// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SHORTCUTS_DIALOG_H_
#define VECOSIM_GUI_SHORTCUTS_DIALOG_H_

#include <vector>

#include <QDialog>
#include <QList>
#include <QString>

class QAction;
class QMenu;
class QTreeWidget;

namespace vecosim::gui {

/// One line of the shortcut overview: the keys and what they do.
struct ShortcutEntry {
    QString keys;         ///< The keys as shown to the user, e.g. "Ctrl+Z" (native text).
    QString description;  ///< What they do, e.g. "Undo".
};

/// A titled group of the shortcut overview, e.g. the entries of one menu or of the orchestration canvas.
struct ShortcutGroup {
    QString title;                       ///< Title, e.g. "Edit (Orchestration tab)".
    std::vector<ShortcutEntry> entries;  ///< The entries, in menu order.
};

/**
 * @brief Describes the actions that have shortcuts: the action's text without mnemonic marks and trailing dots, and all
 * of its shortcuts in native text, e.g. "Ctrl+Y, Ctrl+Shift+Z".
 * @param actions The actions; those without a shortcut, separators and submenus are left out.
 * @return The entries, in the order of the actions.
 */
std::vector<ShortcutEntry> ShortcutEntries(const QList<QAction*>& actions);

/**
 * @brief Describes the actions of a menu that have shortcuts (ShortcutEntries()).
 * @param menu The menu.
 * @param title Title of the group; the menu's title without mnemonic marks if empty.
 * @return The group; it has no entries if no action of the menu has a shortcut.
 */
ShortcutGroup MenuShortcuts(const QMenu& menu, const QString& title = QString());

/**
 * @brief The overview of the keyboard shortcuts (Help > Keyboard Shortcuts): one section per group, with the
 * action and its keys. Native widgets only: a list and a Close button.
 */
class ShortcutsDialog : public QDialog {
    Q_OBJECT

   public:
    /**
     * @brief Creates the dialog.
     * @param groups The groups to show; groups without entries are left out.
     * @param parent Optional Qt parent.
     */
    explicit ShortcutsDialog(const std::vector<ShortcutGroup>& groups, QWidget* parent = nullptr);

    /// @return The list: one top-level item per group, one child per entry (column 0: action, column 1: keys).
    [[nodiscard]] QTreeWidget* List() const { return list_; }

   private:
    QTreeWidget* list_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SHORTCUTS_DIALOG_H_
