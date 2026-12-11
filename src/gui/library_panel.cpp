// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/library_panel.h"

#include <QFileInfo>
#include <QHeaderView>
#include <QMimeData>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "editor/built_in_interfaces.h"

namespace vecosim::gui {

namespace {

constexpr int kPathRole = Qt::UserRole + 1;
constexpr int kEntryRole = Qt::UserRole + 2;

const QString kBuiltInPrefix = QStringLiteral("builtin:");
const QString kFmuPrefix = QStringLiteral("fmu:");

// The tree of the library: its entries are dragged as LibraryPanel::kMimeType data.
class LibraryTree : public QTreeWidget {
   public:
    explicit LibraryTree(QWidget* parent) : QTreeWidget(parent) {}

   protected:
    [[nodiscard]] QStringList mimeTypes() const override { return {QString::fromLatin1(LibraryPanel::kMimeType)}; }

    [[nodiscard]] QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override {
        if (items.size() != 1 || items.constFirst()->data(0, kEntryRole).toString().isEmpty()) {
            return nullptr;
        }
        auto* data = new QMimeData();  // owned by the drag
        data->setData(LibraryPanel::kMimeType, items.constFirst()->data(0, kEntryRole).toString().toUtf8());
        return data;
    }
};

QTreeWidgetItem* Section(QTreeWidget* tree, const QString& title) {
    auto* section = new QTreeWidgetItem(tree, {title});  // owned by the tree
    QFont font = section->font(0);
    font.setBold(true);
    section->setFont(0, font);
    section->setFlags(Qt::ItemIsEnabled);
    section->setExpanded(true);
    return section;
}

void AddBuiltIn(QTreeWidgetItem* section, const cosim::NodeKind kind, const QString& name) {
    const fmi::FmuInterface built_in = editor::BuiltInInterface(kind);
    auto* item = new QTreeWidgetItem(section, {name});  // owned by the section
    item->setToolTip(0, QString::fromStdString(built_in.description));
    item->setData(0, kEntryRole, LibraryPanel::EntryForKind(kind));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
}

}  // namespace

QString LibraryPanel::EntryForKind(const cosim::NodeKind kind) {
    switch (kind) {
        case cosim::NodeKind::kVisualizer:
            return kBuiltInPrefix + QStringLiteral("visualizer");
        case cosim::NodeKind::kTracePlayer:
            return kBuiltInPrefix + QStringLiteral("trace_player");
        case cosim::NodeKind::kTraceWriter:
        case cosim::NodeKind::kFmu:
            break;
    }
    return kBuiltInPrefix + QStringLiteral("trace_writer");
}

QString LibraryPanel::EntryForFmu(const QString& fmu) { return kFmuPrefix + fmu; }

std::optional<cosim::NodeKind> LibraryPanel::KindOfEntry(const QString& entry) {
    if (entry == EntryForKind(cosim::NodeKind::kVisualizer)) {
        return cosim::NodeKind::kVisualizer;
    }
    if (entry == EntryForKind(cosim::NodeKind::kTraceWriter)) {
        return cosim::NodeKind::kTraceWriter;
    }
    if (entry == EntryForKind(cosim::NodeKind::kTracePlayer)) {
        return cosim::NodeKind::kTracePlayer;
    }
    return std::nullopt;
}

QString LibraryPanel::FmuOfEntry(const QString& entry) { return entry.startsWith(kFmuPrefix) ? entry.mid(kFmuPrefix.size()) : QString(); }

LibraryPanel::LibraryPanel(QWidget* parent) : QWidget(parent), tree_(new LibraryTree(this)), add_button_(new QPushButton(tr("Add FMU..."), this)) {
    tree_->setObjectName(QStringLiteral("library"));
    tree_->setHeaderHidden(true);
    tree_->setColumnCount(1);
    tree_->setDragEnabled(true);
    tree_->setDragDropMode(QAbstractItemView::DragOnly);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](const QTreeWidgetItem* item, int /*column*/) {
        const QString entry = item->data(0, kEntryRole).toString();
        if (!entry.isEmpty()) {
            emit EntryActivated(entry);
        }
    });
    built_in_ = Section(tree_, tr("Built-in"));
    AddBuiltIn(built_in_, cosim::NodeKind::kVisualizer, tr("Visualizer"));
    AddBuiltIn(built_in_, cosim::NodeKind::kTraceWriter, tr("Trace Writer"));
    AddBuiltIn(built_in_, cosim::NodeKind::kTracePlayer, tr("Trace Player"));
    bundled_ = Section(tree_, tr("Bundled"));
    recent_ = Section(tree_, tr("Recent FMUs"));
    tree_->expandAll();
    SetBundledFmus({});
    SetRecentFmus({});

    add_button_->setObjectName(QStringLiteral("add_fmu"));
    add_button_->setToolTip(tr("Add an FMU file to the library"));
    connect(add_button_, &QPushButton::clicked, this, &LibraryPanel::AddFmuRequested);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(tree_, 1);
    layout->addWidget(add_button_);
}

void LibraryPanel::Fill(QTreeWidgetItem* section, const QStringList& fmus) {
    qDeleteAll(section->takeChildren());
    for (const QString& fmu : fmus) {
        auto* item = new QTreeWidgetItem(section, {QFileInfo(fmu).completeBaseName()});  // owned by the section
        item->setData(0, kPathRole, fmu);
        item->setData(0, kEntryRole, EntryForFmu(fmu));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        item->setToolTip(0, fmu);
    }
}

void LibraryPanel::SetBundledFmus(const QStringList& fmus) {
    Fill(bundled_, fmus);
    bundled_->setHidden(fmus.isEmpty());
}

void LibraryPanel::SetRecentFmus(const QStringList& fmus) {
    Fill(recent_, fmus);
    if (fmus.isEmpty()) {
        // Empty state: a hint that cannot be selected, dragged or activated, drawn disabled by the style (palette).
        auto* hint = new QTreeWidgetItem(recent_, {tr("FMUs you add appear here")});  // owned by the section
        hint->setFlags(Qt::NoItemFlags);
        hint->setToolTip(0, tr("Add an FMU with Add FMU... below, or drop an .fmu file onto the canvas"));
        QFont font = hint->font(0);
        font.setItalic(true);
        hint->setFont(0, font);
    }
    recent_->setExpanded(true);
}

bool LibraryPanel::ShowsRecentFmusHint() const { return recent_->childCount() == 1 && recent_->child(0)->data(0, kEntryRole).toString().isEmpty(); }

void LibraryPanel::DescribeFmu(const QString& fmu, const QString& description, const QString& display_name) {
    if (fmu.isEmpty()) {
        return;  // never the hint of the empty Recent FMUs, which has no path
    }
    for (QTreeWidgetItem* section : {bundled_, recent_}) {
        for (int index = 0; index < section->childCount(); ++index) {
            QTreeWidgetItem* item = section->child(index);
            if (item->data(0, kPathRole).toString() != fmu) {
                continue;
            }
            item->setToolTip(0, description.isEmpty() ? fmu : description + QStringLiteral("\n") + fmu);
            if (section == bundled_ && !display_name.isEmpty()) {
                item->setText(0, display_name);
            }
        }
    }
}

}  // namespace vecosim::gui
