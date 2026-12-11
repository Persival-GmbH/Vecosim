// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The actions and context menus of the Orchestration tab: kept apart from
// orchestration_tab.cpp, which holds the tab's state and edits.

#include <algorithm>

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTextEdit>

#include "editor/system_checks.h"
#include "editor/system_edits.h"
#include "gui/library_panel.h"
#include "gui/orchestration_tab.h"
#include "gui/properties_panel.h"
#include "gui/system_canvas_view.h"

namespace vecosim::gui {

namespace {

QString Text(const std::string& text) { return QString::fromStdString(text); }

// Factor of one Zoom In or Zoom Out step.
constexpr double kZoomStep = 1.25;

bool IsConnectedAt(const ssp::SsdDocument& document, const std::string& component, const std::string& port) {
    return std::any_of(document.connections.begin(), document.connections.end(), [&](const ssp::SsdConnection& connection) {
        return (connection.from.node == component && connection.from.port == port) || (connection.to.node == component && connection.to.port == port);
    });
}

const ssp::SsdComponent* Visualizer(const ssp::SsdDocument& document) {
    const auto found =
        std::find_if(document.components.begin(), document.components.end(), [](const ssp::SsdComponent& candidate) { return candidate.kind == cosim::NodeKind::kVisualizer; });
    return found == document.components.end() ? nullptr : &*found;
}

}  // namespace

void OrchestrationTab::ShowContextMenu(const CanvasTarget& target, const QPoint& screen_position, const QPointF& scene_position) {
    if (locked_ || !system_) {
        return;
    }
    QMenu menu(this);
    switch (target.kind) {
        case CanvasTarget::Kind::kCanvas:
            menu.addAction(tr("Add FMU..."), this, [this, scene_position] { ShowAddFmuDialog(scene_position); });
            menu.addAction(tr("Add Visualizer"), this, [this, scene_position] { AddBuiltIn(cosim::NodeKind::kVisualizer, scene_position); });
            menu.addAction(tr("Add Trace Writer"), this, [this, scene_position] { AddBuiltIn(cosim::NodeKind::kTraceWriter, scene_position); });
            menu.addAction(tr("Add Trace Player"), this, [this, scene_position] { AddBuiltIn(cosim::NodeKind::kTracePlayer, scene_position); });
            menu.addSeparator();
            menu.addAction(select_all_action_);
            menu.addAction(tr("Fit"), view_, &SystemCanvasView::FitAll);
            break;
        case CanvasTarget::Kind::kNode:
            AddNodeActions(menu, target.component);
            break;
        case CanvasTarget::Kind::kPort:
            AddPortActions(menu, target);
            break;
        case CanvasTarget::Kind::kConnection:
            // The connection was selected by the click, so Record Selected Output (Ctrl+R) records its output.
            menu.addAction(record_output_action_);
            menu.addSeparator();
            menu.addAction(delete_action_);
            break;
    }
    if (!menu.isEmpty()) {
        menu.exec(screen_position);
    }
}

void OrchestrationTab::AddNodeActions(QMenu& menu, const std::string& name) {
    menu.addAction(rename_action_);
    menu.addAction(delete_action_);
    const ssp::SsdComponent* component = editor::FindComponent(system_->Document(), name);
    if (component == nullptr) {
        return;
    }
    if (component->kind == cosim::NodeKind::kFmu) {
        // A missing FMU is located again, a changed one updates the node's ports.
        menu.addSeparator();
        menu.addAction(tr("Locate FMU..."), this, [this, name] { LocateFmu(name); });
        QAction* update = menu.addAction(tr("Update Node"), this, [this, name] { UpdateNode(name); });
        const auto interfaces = Interfaces();
        const auto found = interfaces.find(component->source);
        const bool changed = found != interfaces.end() && editor::CompareInterface(system_->Document(), name, *found->second).Changed();
        update->setEnabled(changed);
        update->setToolTip(changed ? tr("Take the ports of the changed FMU") : tr("The node has the ports of its FMU"));
    }
    // The recording actions with their shortcuts; the click selected the node, which they act on.
    if (component->kind == cosim::NodeKind::kVisualizer) {
        menu.addSeparator();
        menu.addAction(record_all_action_);
    } else if (record_output_action_->isEnabled()) {
        menu.addSeparator();
        menu.addAction(record_output_action_);
    }
}

void OrchestrationTab::AddPortActions(QMenu& menu, const CanvasTarget& target) {
    const ssp::SsdDocument& document = system_->Document();
    const ssp::SsdComponent* component = editor::FindComponent(document, target.component);
    const ssp::SsdComponent* visualizer = Visualizer(document);
    const editor::InterfaceMap interfaces = Interfaces();
    if (target.direction == ssp::PortDirection::kOutput) {
        const cosim::PortRef from {target.component, target.port};
        if (visualizer != nullptr) {
            const std::string visualizer_name = visualizer->name;
            QAction* show = menu.addAction(tr("Show in Visualizer"), this, [this, from, visualizer_name] {
                const ssp::SsdComponent* current = editor::FindComponent(system_->Document(), visualizer_name);
                if (current != nullptr) {
                    ConnectPorts(from, cosim::PortRef {visualizer_name, editor::FreeVisualizerInput(*current)});
                }
            });
            const editor::ConnectCheck check = editor::CanConnect(document, interfaces, from, cosim::PortRef {visualizer_name, editor::FreeVisualizerInput(*visualizer)});
            show->setEnabled(check.allowed);
            show->setToolTip(Text(check.reason));
        }
        // An ordinary trace writer node connected to the output.
        QAction* record = menu.addAction(tr("Record"), this, [this, from] { RecordOutput(from.node, from.port); });
        record->setToolTip(tr("Add a trace writer that records this output"));
    }
    if (component != nullptr && component->kind == cosim::NodeKind::kVisualizer && target.direction == ssp::PortDirection::kInput) {
        const std::string visualizer_name = component->name;
        const std::string input = target.port;
        QAction* ground_truth = menu.addAction(tr("Use as Ground-Truth Source"), this, [this, visualizer_name, input] { UseAsGroundTruth(visualizer_name, input); });
        ground_truth->setCheckable(true);
        ground_truth->setChecked(editor::GroundTruthInput(document, *component, interfaces) == input);
    }
    if (IsConnectedAt(document, target.component, target.port)) {
        const std::string name = target.component;
        const std::string port = target.port;
        menu.addAction(tr("Disconnect"), this, [this, name, port] { DisconnectPort(name, port); });
    }
}

void OrchestrationTab::CreateActions() {
    run_action_->setObjectName(QStringLiteral("run_system"));
    run_action_->setShortcut(QKeySequence(Qt::Key_F5));
    run_action_->setToolTip(tr("Run the system and show it in the Visualization tab (F5)"));
    stop_action_->setObjectName(QStringLiteral("stop_system"));
    stop_action_->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F5));
    stop_action_->setToolTip(tr("Stop the running system (Shift+F5)"));
    check_configuration_action_->setObjectName(QStringLiteral("check_configuration"));
    check_configuration_action_->setToolTip(tr("Check the system's configuration and list its problems"));
    connect(run_action_, &QAction::triggered, this, &OrchestrationTab::RunRequested);
    connect(stop_action_, &QAction::triggered, this, &OrchestrationTab::StopRequested);
    connect(check_configuration_action_, &QAction::triggered, this, &OrchestrationTab::ShowProblems);

    // Edit, with the platform's standard shortcuts.
    undo_action_ = new QAction(tr("&Undo"), this);
    undo_action_->setObjectName(QStringLiteral("undo"));
    undo_action_->setShortcut(QKeySequence::Undo);
    // A text field with the focus keeps its own editing: the actions act on its text instead.
    connect(undo_action_, &QAction::triggered, this, [this] {
        if (!ForwardToTextField(TextCommand::kUndo)) {
            Undo();
        }
    });
    redo_action_ = new QAction(tr("&Redo"), this);
    redo_action_->setObjectName(QStringLiteral("redo"));
    redo_action_->setShortcuts(QKeySequence::Redo);
    connect(redo_action_, &QAction::triggered, this, [this] {
        if (!ForwardToTextField(TextCommand::kRedo)) {
            Redo();
        }
    });
    delete_action_ = new QAction(tr("&Delete"), this);
    delete_action_->setObjectName(QStringLiteral("delete"));
    delete_action_->setShortcut(QKeySequence::Delete);
    delete_action_->setToolTip(tr("Remove the selected nodes and connections"));
    connect(delete_action_, &QAction::triggered, this, [this] {
        if (!ForwardToTextField(TextCommand::kDelete) && !FocusOutsideCanvas()) {
            DeleteSelection();
        }
    });
    rename_action_ = new QAction(tr("Re&name..."), this);
    rename_action_->setObjectName(QStringLiteral("rename"));
    rename_action_->setShortcut(QKeySequence(Qt::Key_F2));
    connect(rename_action_, &QAction::triggered, this, &OrchestrationTab::RenameSelected);
    select_all_action_ = new QAction(tr("Select &All"), this);
    select_all_action_->setObjectName(QStringLiteral("select_all"));
    select_all_action_->setShortcut(QKeySequence::SelectAll);
    connect(select_all_action_, &QAction::triggered, this, [this] {
        if (!ForwardToTextField(TextCommand::kSelectAll) && !FocusOutsideCanvas()) {
            scene_->SelectAll();
        }
    });

    // Recording: ordinary trace writer nodes, like the context menu entries.
    record_output_action_ = new QAction(tr("&Record Selected Output"), this);
    record_output_action_->setObjectName(QStringLiteral("record_output"));
    record_output_action_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    record_output_action_->setToolTip(tr("Add a trace writer that records the output of the selected connection or node"));
    connect(record_output_action_, &QAction::triggered, this, &OrchestrationTab::RecordSelectedOutput);
    record_all_action_ = new QAction(tr("Record &All Visualized Streams"), this);
    record_all_action_->setObjectName(QStringLiteral("record_all"));
    record_all_action_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
    record_all_action_->setToolTip(tr("Add a trace writer for every stream the visualizer shows that is not recorded yet"));
    connect(record_all_action_, &QAction::triggered, this, &OrchestrationTab::RecordAllVisualizedStreams);

    // Zoom of the canvas, with the platform's standard shortcuts; only while the keyboard focus is in this tab.
    zoom_in_action_ = new QAction(tr("Zoom &In"), this);
    zoom_in_action_->setObjectName(QStringLiteral("zoom_in"));
    // Ctrl+= as well where Ctrl++ needs Shift; only once if the platform's Zoom In is Ctrl+= already.
    QList<QKeySequence> zoom_in = QKeySequence::keyBindings(QKeySequence::ZoomIn);
    if (!zoom_in.contains(QKeySequence(Qt::CTRL | Qt::Key_Equal))) {
        zoom_in.append(QKeySequence(Qt::CTRL | Qt::Key_Equal));
    }
    zoom_in_action_->setShortcuts(zoom_in);
    connect(zoom_in_action_, &QAction::triggered, this, [this] { view_->SetZoom(view_->Zoom() * kZoomStep); });
    zoom_out_action_ = new QAction(tr("Zoom &Out"), this);
    zoom_out_action_->setObjectName(QStringLiteral("zoom_out"));
    zoom_out_action_->setShortcut(QKeySequence::ZoomOut);
    connect(zoom_out_action_, &QAction::triggered, this, [this] { view_->SetZoom(view_->Zoom() / kZoomStep); });
    actual_size_action_ = new QAction(tr("100%"), this);
    actual_size_action_->setObjectName(QStringLiteral("actual_size"));
    actual_size_action_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    actual_size_action_->setToolTip(tr("Zoom to 100% (%1)").arg(actual_size_action_->shortcut().toString(QKeySequence::NativeText)));
    connect(actual_size_action_, &QAction::triggered, this, [this] { view_->SetZoom(1.0); });
    for (QAction* action : {zoom_in_action_, zoom_out_action_, actual_size_action_}) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    }
}

bool OrchestrationTab::ForwardToTextField(const TextCommand command) {
    QWidget* focus = QApplication::focusWidget();
    if (auto* combo = qobject_cast<QComboBox*>(focus); combo != nullptr && combo->isEditable()) {
        focus = combo->lineEdit();
    }
    if (auto* line = qobject_cast<QLineEdit*>(focus)) {
        switch (command) {
            case TextCommand::kUndo:
                line->undo();
                break;
            case TextCommand::kRedo:
                line->redo();
                break;
            case TextCommand::kDelete:
                line->del();
                break;
            case TextCommand::kSelectAll:
                line->selectAll();
                break;
        }
        return true;
    }
    const auto forward = [command](auto* text) {
        if (text->isReadOnly()) {
            return;  // the key is the field's, but a read-only text does not change
        }
        switch (command) {
            case TextCommand::kUndo:
                text->undo();
                break;
            case TextCommand::kRedo:
                text->redo();
                break;
            case TextCommand::kDelete:
                text->textCursor().deleteChar();
                break;
            case TextCommand::kSelectAll:
                text->selectAll();
                break;
        }
    };
    if (auto* text = qobject_cast<QTextEdit*>(focus)) {
        forward(text);
        return true;
    }
    if (auto* text = qobject_cast<QPlainTextEdit*>(focus)) {
        forward(text);
        return true;
    }
    return false;
}

bool OrchestrationTab::FocusOutsideCanvas() const {
    const QWidget* focus = QApplication::focusWidget();
    return focus != nullptr && (properties_->isAncestorOf(focus) || library_->isAncestorOf(focus));
}

}  // namespace vecosim::gui
