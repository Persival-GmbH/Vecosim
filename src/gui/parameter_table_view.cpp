// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/parameter_table_view.h"

#include <algorithm>
#include <utility>

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "editor/system_edits.h"
#include "gui/design_tokens.h"
#include "gui/validated_line_edit.h"
#include "ssp/ssd_validation.h"

namespace vecosim::gui {

namespace {

// How a row is drawn, kept in the row so that it can be recolored when the palette changes.
enum class RowStyle : std::uint8_t {
    kDefault = 0,   ///< A default value of the FMU: greyed.
    kModified = 1,  ///< A value set in the SSD: bold.
    kUnknown = 2,   ///< A value the FMU does not know: warning color, bold.
};

constexpr int kRowStyleRole = Qt::UserRole + 1;
constexpr int kRowIndexRole = Qt::UserRole + 2;

QString Text(const std::string& text) { return QString::fromStdString(text); }

bool IsEnterOrTab(const QEvent* event) {
    if (event->type() != QEvent::KeyPress) {
        return false;
    }
    const auto* key_event = dynamic_cast<const QKeyEvent*>(event);
    if (key_event == nullptr) {
        return false;
    }
    const int key = key_event->key();
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Tab || key == Qt::Key_Backtab;
}

/// Edits a value in place with a ValidatedLineEdit: text that does not fit is marked and not committed.
class ValueDelegate : public QStyledItemDelegate {
   public:
    explicit ValueDelegate(ParameterTableView* view) : QStyledItemDelegate(view), view_(view) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& /*option*/, const QModelIndex& index) const override {
        auto* editor = new ValidatedLineEdit(parent);  // NOLINT(cppcoreguidelines-owning-memory): owned by the view
        const std::string name = index.siblingAtColumn(ParameterTableView::kNameColumn).data(Qt::UserRole).toString().toStdString();
        // The editor lives in the view's viewport, so the view outlives it.
        const ParameterTableView* view = view_;
        editor->SetChecker([view, name](const QString& text) { return view->CheckText(name, text); });
        return editor;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        if (auto* line = qobject_cast<ValidatedLineEdit*>(editor)) {
            line->SetCommittedText(index.data(Qt::EditRole).toString());
        }
    }

    void setModelData(QWidget* editor, QAbstractItemModel* /*model*/, const QModelIndex& index) const override {
        // The model is not changed here: the edit is committed to the document, which then fills the table again.
        const auto* line = qobject_cast<const ValidatedLineEdit*>(editor);
        if (line == nullptr || !line->IsValid() || line->text() == line->CommittedText()) {
            return;
        }
        const std::string name = index.siblingAtColumn(ParameterTableView::kNameColumn).data(Qt::UserRole).toString().toStdString();
        view_->CommitText(name, line->text());
    }

    bool eventFilter(QObject* object, QEvent* event) override {
        // Enter on text that does not fit keeps the editor open with the text marked; Escape still cancels.
        auto* line = qobject_cast<ValidatedLineEdit*>(object);
        // Tab does the same; leaving the editor by a click elsewhere drops text that does not fit.
        if (line != nullptr && IsEnterOrTab(event) && !line->IsValid()) {
            return true;
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }

   private:
    ParameterTableView* view_;
};

}  // namespace

ParameterTableView::ParameterTableView(QWidget* parent)
    : QWidget(parent), filter_(new QLineEdit(this)), table_(new QTreeWidget(this)), reset_(new QPushButton(tr("Reset"), this)), browse_(new QPushButton(tr("Browse..."), this)) {
    filter_->setObjectName(QStringLiteral("parameter_filter"));
    filter_->setPlaceholderText(tr("Filter parameters"));
    filter_->setClearButtonEnabled(true);
    table_->setObjectName(QStringLiteral("properties_table"));
    table_->setColumnCount(3);
    table_->setHeaderLabels({tr("Parameter"), tr("Value"), tr("Type")});
    table_->setRootIsDecorated(false);
    table_->setUniformRowHeights(true);
    table_->setAlternatingRowColors(true);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    table_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->header()->setStretchLastSection(false);
    table_->header()->setSectionResizeMode(kValueColumn, QHeaderView::Stretch);
    table_->setItemDelegateForColumn(kValueColumn, new ValueDelegate(this));  // NOLINT(cppcoreguidelines-owning-memory): owned by this view
    reset_->setObjectName(QStringLiteral("parameter_reset"));
    reset_->setToolTip(tr("Remove the value from the system, so that the FMU's default applies"));
    browse_->setObjectName(QStringLiteral("parameter_browse"));
    browse_->setToolTip(tr("Choose a file or folder for the parameter; it is saved relative to the system file"));

    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(reset_);
    buttons->addWidget(browse_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(filter_);
    layout->addWidget(table_, 1);
    layout->addLayout(buttons);

    connect(filter_, &QLineEdit::textChanged, this, &ParameterTableView::ApplyFilter);
    connect(table_, &QTreeWidget::itemChanged, this, &ParameterTableView::OnItemChanged);
    connect(table_, &QTreeWidget::currentItemChanged, this, &ParameterTableView::UpdateButtons);
    connect(reset_, &QPushButton::clicked, this, &ParameterTableView::ResetCurrent);
    connect(browse_, &QPushButton::clicked, this, &ParameterTableView::BrowseCurrent);
    UpdateButtons();
}

void ParameterTableView::SetCommitter(Committer committer) { committer_ = std::move(committer); }

void ParameterTableView::SetPathAsker(PathAsker asker) { path_asker_ = std::move(asker); }

void ParameterTableView::SetRows(const std::string& component, std::vector<editor::ParameterRow> rows, const std::filesystem::path& base_directory) {
    const QString current = table_->currentItem() != nullptr && component == component_ ? table_->currentItem()->data(kNameColumn, Qt::UserRole).toString() : QString();
    component_ = component;
    rows_ = std::move(rows);
    base_directory_ = base_directory;
    filling_ = true;
    table_->clear();
    for (std::size_t index = 0; index < rows_.size(); ++index) {
        const editor::ParameterRow& row = rows_[index];
        auto* item = new QTreeWidgetItem(table_);  // NOLINT(cppcoreguidelines-owning-memory): owned by the table
        item->setText(kNameColumn, Text(row.name));
        item->setData(kNameColumn, Qt::UserRole, Text(row.name));
        item->setData(kNameColumn, kRowIndexRole, static_cast<int>(index));
        item->setText(kTypeColumn, Text(row.type));
        if (row.value_type == ssp::ParameterType::kBoolean) {
            const bool value = ssp::ParseBoolean(row.value).value_or(false);
            item->setText(kValueColumn, value ? QStringLiteral("true") : QStringLiteral("false"));
            item->setCheckState(kValueColumn, value ? Qt::Checked : Qt::Unchecked);
        } else {
            item->setText(kValueColumn, Text(row.value));
        }
        QString tool_tip = Text(row.description);
        RowStyle style = row.modified ? RowStyle::kModified : RowStyle::kDefault;
        if (row.unknown_to_fmu) {
            style = RowStyle::kUnknown;
            tool_tip = tr("The FMU has no parameter of this name; the value is ignored. Remove it with Remove.");
        } else if (row.modified && row.default_value) {
            tool_tip += (tool_tip.isEmpty() ? QString() : QStringLiteral("\n")) + tr("Default: %1").arg(Text(*row.default_value));
        }
        item->setData(kNameColumn, kRowStyleRole, static_cast<int>(style));
        for (int column = 0; column < table_->columnCount(); ++column) {
            item->setToolTip(column, tool_tip);
        }
        if (row.is_path) {
            // Whether a String is a path is decided automatically (the FMU's path guess, known FMUs, vc:Path).
            item->setToolTip(kValueColumn, (tool_tip.isEmpty() ? QString() : tool_tip + QStringLiteral("\n")) + tr("A path, saved relative to the system file"));
        }
        if (Text(row.name) == current) {
            table_->setCurrentItem(item);
        }
    }
    SetEditable(editable_);
    filling_ = false;
    Recolor();
    ApplyFilter();
    UpdateButtons();
}

void ParameterTableView::SetEditable(const bool editable) {
    editable_ = editable;
    const bool was_filling = filling_;
    filling_ = true;
    for (int index = 0; index < table_->topLevelItemCount(); ++index) {
        QTreeWidgetItem* item = table_->topLevelItem(index);
        const editor::ParameterRow* row = RowOf(item);
        if (row == nullptr) {
            continue;
        }
        // Flags are per row: a Boolean's value is a check box, other values are edited as text.
        Qt::ItemFlags flags = Qt::ItemIsSelectable | Qt::ItemIsEnabled;
        if (editable && row->value_type != ssp::ParameterType::kBoolean) {
            flags |= Qt::ItemIsEditable;
        }
        if (editable && row->value_type == ssp::ParameterType::kBoolean) {
            flags |= Qt::ItemIsUserCheckable;
        }
        item->setFlags(flags);
    }
    filling_ = was_filling;
    UpdateButtons();
}

QTreeWidgetItem* ParameterTableView::Item(const std::string& name) const {
    for (int index = 0; index < table_->topLevelItemCount(); ++index) {
        QTreeWidgetItem* item = table_->topLevelItem(index);
        if (item->data(kNameColumn, Qt::UserRole).toString() == Text(name)) {
            return item;
        }
    }
    return nullptr;
}

QString ParameterTableView::CheckText(const std::string& name, const QString& text) const {
    const auto row = std::find_if(rows_.begin(), rows_.end(), [&name](const editor::ParameterRow& candidate) { return candidate.name == name; });
    if (row == rows_.end()) {
        return {};
    }
    const editor::ParameterCommit commit = editor::CommitParameterText(*row, text.toStdString(), base_directory_);
    return commit.action == editor::CommitAction::kInvalid ? Text(commit.problem) : QString();
}

QString ParameterTableView::CommitText(const std::string& name, const QString& text) {
    const auto row = std::find_if(rows_.begin(), rows_.end(), [&name](const editor::ParameterRow& candidate) { return candidate.name == name; });
    if (row == rows_.end()) {
        return tr("The component has no parameter %1.").arg(Text(name));
    }
    const editor::ParameterCommit commit = editor::CommitParameterText(*row, text.toStdString(), base_directory_);
    if (commit.action == editor::CommitAction::kInvalid) {
        return Text(commit.problem);
    }
    Commit(*row, commit);
    return {};
}

void ParameterTableView::Commit(const editor::ParameterRow& row, const editor::ParameterCommit& commit) {
    if (!committer_ || !editable_) {
        return;
    }
    const std::string component = component_;
    const std::string name = row.name;
    switch (commit.action) {
        case editor::CommitAction::kSet:
            committer_(
                [component, name, commit](const ssp::SsdDocument& document) {
                    const ssp::SsdDocument edited = editor::SetParameter(document, component, name, commit.type, commit.value);
                    return commit.is_path ? editor::SetPathParameter(edited, component, name, true) : edited;
                },
                tr("Set %1").arg(Text(name)));
            break;
        case editor::CommitAction::kReset:
            committer_([component, name](const ssp::SsdDocument& document) { return editor::ResetParameter(document, component, name); }, tr("Reset %1").arg(Text(name)));
            break;
        case editor::CommitAction::kNone:
        case editor::CommitAction::kInvalid:
            break;
    }
}

void ParameterTableView::OnItemChanged(QTreeWidgetItem* item, const int column) {
    const editor::ParameterRow* row = RowOf(item);
    if (filling_ || row == nullptr || !editable_) {
        return;
    }
    if (column == kValueColumn && row->value_type == ssp::ParameterType::kBoolean) {
        const bool checked = item->checkState(kValueColumn) == Qt::Checked;
        if (checked != ssp::ParseBoolean(row->value).value_or(false)) {
            Commit(*row, editor::CommitParameterText(*row, checked ? "true" : "false", base_directory_));
        }
    }
}

void ParameterTableView::ResetCurrent() {
    if (const editor::ParameterRow* row = RowOf(table_->currentItem()); row != nullptr && row->modified) {
        editor::ParameterCommit commit;
        commit.action = editor::CommitAction::kReset;
        Commit(*row, commit);
    }
}

void ParameterTableView::BrowseCurrent() {
    const editor::ParameterRow* row = RowOf(table_->currentItem());
    if (row == nullptr || row->value_type != ssp::ParameterType::kString || !path_asker_) {
        return;
    }
    const editor::ParameterRow chosen = *row;
    const PathKind kind = editor::IsFolderParameter(chosen.name) ? PathKind::kFolder : PathKind::kFile;
    const QString path = path_asker_(kind, tr("Choose %1").arg(Text(chosen.name)), chosen.is_path ? Text(chosen.value) : Text(base_directory_.u8string()));
    if (path.isEmpty()) {
        return;
    }
    editor::ParameterRow as_path = chosen;
    as_path.is_path = true;
    const editor::ParameterCommit commit = editor::CommitParameterText(as_path, path.toStdString(), base_directory_);
    if (commit.action == editor::CommitAction::kSet) {
        Commit(chosen, commit);
    } else if (commit.action == editor::CommitAction::kNone && !(chosen.modified && chosen.is_path)) {
        // The chosen path is the value already: it becomes a value of the SSD marked as path.
        editor::ParameterCommit set;
        set.action = editor::CommitAction::kSet;
        set.type = ssp::ParameterType::kString;
        set.value = editor::AbsolutePath(chosen.value, base_directory_).value_or(chosen.value);
        set.is_path = true;
        Commit(chosen, set);
    }
}

void ParameterTableView::ApplyFilter() {
    const QString filter = filter_->text().trimmed();
    for (int index = 0; index < table_->topLevelItemCount(); ++index) {
        QTreeWidgetItem* item = table_->topLevelItem(index);
        const editor::ParameterRow* row = RowOf(item);
        const bool shown =
            filter.isEmpty() || item->text(kNameColumn).contains(filter, Qt::CaseInsensitive) || (row != nullptr && Text(row->description).contains(filter, Qt::CaseInsensitive));
        item->setHidden(!shown);
    }
}

void ParameterTableView::UpdateButtons() {
    const editor::ParameterRow* row = RowOf(table_->currentItem());
    reset_->setText(row != nullptr && row->unknown_to_fmu ? tr("Remove") : tr("Reset"));
    reset_->setEnabled(editable_ && row != nullptr && row->modified);
    browse_->setEnabled(editable_ && row != nullptr && row->value_type == ssp::ParameterType::kString);
}

const editor::ParameterRow* ParameterTableView::RowOf(const QTreeWidgetItem* item) const {
    if (item == nullptr) {
        return nullptr;
    }
    const int index = item->data(kNameColumn, kRowIndexRole).toInt();
    return index >= 0 && static_cast<std::size_t>(index) < rows_.size() ? &rows_[static_cast<std::size_t>(index)] : nullptr;
}

void ParameterTableView::Recolor() {
    const bool was_filling = filling_;
    filling_ = true;
    const QPalette colors = table_->palette();
    for (int index = 0; index < table_->topLevelItemCount(); ++index) {
        QTreeWidgetItem* item = table_->topLevelItem(index);
        const auto style = static_cast<RowStyle>(item->data(kNameColumn, kRowStyleRole).toInt());
        QFont font = table_->font();
        font.setBold(style != RowStyle::kDefault);
        QColor color = colors.color(QPalette::Text);
        if (style == RowStyle::kDefault) {
            color = colors.color(QPalette::PlaceholderText);
        } else if (style == RowStyle::kUnknown) {
            color = design_tokens::WarningColor(colors);
        }
        for (int column = 0; column < table_->columnCount(); ++column) {
            item->setFont(column, font);
            item->setForeground(column, color);
        }
    }
    filling_ = was_filling;
}

void ParameterTableView::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        Recolor();
    }
}

}  // namespace vecosim::gui
