// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/shortcuts_dialog.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QFont>
#include <QHeaderView>
#include <QKeySequence>
#include <QMenu>
#include <QStringList>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace vecosim::gui {

namespace {

// Initial size of the dialog.
constexpr int kDialogWidth = 560;
constexpr int kDialogHeight = 640;

// The text of an action as a description: "&Open..." gives "Open", "Save &As..." gives "Save As"; "&&" stays "&".
QString PlainText(const QString& text) {
    QString plain = text;
    plain.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    plain.remove(QLatin1Char('&'));
    plain.replace(QStringLiteral("\x01"), QStringLiteral("&"));
    while (plain.endsWith(QLatin1Char('.')) || plain.endsWith(QChar(0x2026))) {
        plain.chop(1);
    }
    return plain.trimmed();
}

}  // namespace

std::vector<ShortcutEntry> ShortcutEntries(const QList<QAction*>& actions) {
    std::vector<ShortcutEntry> entries;
    for (const QAction* action : actions) {
        if (action == nullptr || action->isSeparator() || action->menu() != nullptr || action->shortcuts().isEmpty()) {
            continue;
        }
        QStringList keys;
        for (const QKeySequence& shortcut : action->shortcuts()) {
            keys << shortcut.toString(QKeySequence::NativeText);
        }
        entries.push_back(ShortcutEntry {keys.join(QStringLiteral(", ")), PlainText(action->text())});
    }
    return entries;
}

ShortcutGroup MenuShortcuts(const QMenu& menu, const QString& title) { return ShortcutGroup {title.isEmpty() ? PlainText(menu.title()) : title, ShortcutEntries(menu.actions())}; }

ShortcutsDialog::ShortcutsDialog(const std::vector<ShortcutGroup>& groups, QWidget* parent) : QDialog(parent), list_(new QTreeWidget(this)) {
    setWindowTitle(tr("Keyboard Shortcuts"));
    list_->setObjectName(QStringLiteral("shortcut_list"));
    list_->setColumnCount(2);
    list_->setHeaderLabels({tr("Action"), tr("Shortcut")});
    list_->setRootIsDecorated(false);
    list_->setItemsExpandable(false);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setFocusPolicy(Qt::StrongFocus);
    for (const ShortcutGroup& group : groups) {
        if (group.entries.empty()) {
            continue;
        }
        auto* header = new QTreeWidgetItem(list_, {group.title});  // owned by the list
        QFont bold = header->font(0);
        bold.setBold(true);
        header->setFont(0, bold);
        header->setFirstColumnSpanned(true);
        for (const ShortcutEntry& entry : group.entries) {
            new QTreeWidgetItem(header, {entry.description, entry.keys});  // owned by the header item
        }
    }
    list_->expandAll();
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    list_->header()->setStretchLastSection(false);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(list_);
    layout->addWidget(buttons);
    resize(kDialogWidth, kDialogHeight);
}

}  // namespace vecosim::gui
