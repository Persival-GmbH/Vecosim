// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/orchestration_tab.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <string_view>
#include <utility>

#include <QAction>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

#include "cosim/cosim_error.h"
#include "editor/system_checks.h"
#include "editor/system_edits.h"
#include "fmi/known_fmus.h"
#include "gui/canvas_items.h"
#include "gui/design_tokens.h"
#include "gui/library_panel.h"
#include "gui/media_icons.h"
#include "gui/problems_dialog.h"
#include "gui/properties_panel.h"
#include "gui/settings_store.h"
#include "gui/system_canvas_view.h"

namespace vecosim::gui {

namespace {

// Initial widths of library, canvas and properties.
constexpr int kLibraryWidth = 220;
constexpr int kCanvasWidth = 760;
constexpr int kPropertiesWidth = 320;

// Two nodes closer than this count as placed at the same point; a new node is then moved on.
constexpr qreal kSamePlace = 1.0;

// The absolute path of a file in generic form (forward slashes), as FMU sources are kept in memory.
std::string GenericAbsolute(const QString& path) { return std::filesystem::u8path(QFileInfo(path).absoluteFilePath().toStdString()).generic_u8string(); }

QString Text(const std::string& text) { return QString::fromStdString(text); }

QString ViewText(const std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

// The tooltip text of a bundled FMU that Vecosim knows: its description and what it needs to run.
QString LibraryDescription(const fmi::KnownBundledFmu& known) {
    QString description = ViewText(known.description);
    if (!known.note.empty()) {
        description += QStringLiteral("\n") + ViewText(known.note);
    }
    return description;
}

}  // namespace

OrchestrationTab::OrchestrationTab(std::shared_ptr<report::Reporter> reporter, QWidget* parent)
    : QWidget(parent),
      reporter_(std::move(reporter)),
      text_asker_([this](const QString& title, const QString& label, const QString& text) -> std::optional<QString> {
          bool accepted = false;
          const QString answer = QInputDialog::getText(this, title, label, QLineEdit::Normal, text, &accepted);
          return accepted ? std::optional<QString>(answer) : std::nullopt;
      }),
      path_asker_([this](const PathKind kind, const QString& title, const QString& start) {
          switch (kind) {
              case PathKind::kFolder:
                  return QFileDialog::getExistingDirectory(this, title, start);
              case PathKind::kFmu:
                  return QFileDialog::getOpenFileName(this, title, start, tr("FMUs (*.fmu)"));
              case PathKind::kTrace:
                  return QFileDialog::getOpenFileName(this, title, start, tr("OSI traces (*.osi *.mcap)"));
              case PathKind::kFile:
                  break;
          }
          return QFileDialog::getOpenFileName(this, title, start);
      }),
      scene_(new SystemScene(this)),
      view_(new SystemCanvasView(scene_, this)),
      properties_(new PropertiesPanel(this)),
      library_(new LibraryPanel(this)),
      banner_(new QFrame(this)),
      run_action_(new QAction(MediaControlIcon(MediaIcon::kPlay, *style()), tr("&Run"), this)),
      stop_action_(new QAction(MediaControlIcon(MediaIcon::kStop, *style()), tr("S&top"), this)),
      check_configuration_action_(new QAction(tr("Check &Configuration"), this)) {
    CreateActions();

    auto* toolbar = new QToolBar(this);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(run_action_);
    toolbar->addAction(stop_action_);
    toolbar->addAction(check_configuration_action_);
    toolbar->addSeparator();
    // Nodes are added from the library on the left, so the toolbar holds the run and the view only.
    QAction* fit_action = toolbar->addAction(tr("Fit"));
    fit_action->setToolTip(tr("Show the whole system (F on the canvas)"));
    connect(fit_action, &QAction::triggered, view_, &SystemCanvasView::FitAll);
    toolbar->addAction(actual_size_action_);
    // The zoom shortcuts work while the keyboard focus is anywhere in this tab, never in the Visualization tab.
    addActions(ZoomActions());
    // The recording shortcuts work while this tab is shown; the canvas context menus offer them too.
    addActions({record_output_action_, record_all_action_});

    // Shown while a run is active.
    QFrame* banner_frame = banner_;
    banner_frame->setObjectName(QStringLiteral("run_lock_banner"));
    banner_frame->setFrameShape(QFrame::StyledPanel);
    auto* banner_layout = new QHBoxLayout(banner_frame);
    banner_layout->addWidget(new QLabel(tr("The system is running. Stop the run to edit it."), banner_frame), 1);
    auto* banner_stop = new QPushButton(tr("Stop"), banner_frame);
    connect(banner_stop, &QPushButton::clicked, this, &OrchestrationTab::StopRequested);
    banner_layout->addWidget(banner_stop);
    banner_frame->hide();

    auto* canvas = new QWidget(this);
    auto* canvas_layout = new QVBoxLayout(canvas);
    canvas_layout->setContentsMargins(0, 0, 0, 0);
    canvas_layout->addWidget(toolbar);
    canvas_layout->addWidget(banner_frame);
    canvas_layout->addWidget(view_, 1);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(library_);
    splitter->addWidget(canvas);
    splitter->addWidget(properties_);
    splitter->setStretchFactor(1, 1);
    splitter->setCollapsible(1, false);
    splitter->setSizes({kLibraryWidth, kCanvasWidth, kPropertiesWidth});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    connect(scene_, &QGraphicsScene::selectionChanged, this, [this] {
        UpdateProperties();
        UpdateActions();
    });
    connect(scene_, &SystemScene::NodesMoved, this, [this](const CanvasPositions& positions, const CanvasSizes& sizes) { MoveNodes(positions, sizes); });
    connect(view_, &SystemCanvasView::MoveRequested, this, &OrchestrationTab::MoveSelectedNodes);
    connect(scene_, &SystemScene::ConnectRequested, this, &OrchestrationTab::ConnectPorts);
    connect(scene_, &SystemScene::StatusMessage, this, &OrchestrationTab::ShowMessage);
    connect(scene_, &SystemScene::ContextMenuRequested, this, &OrchestrationTab::ShowContextMenu);
    connect(view_, &SystemCanvasView::FmusDropped, this, [this](const QStringList& files, const QPointF& position) {
        QPointF next = position;
        for (const QString& file : files) {
            AddFmu(file, next);
            next += QPointF(design_tokens::kGridSpacing, design_tokens::kGridSpacing);
        }
    });
    connect(view_, &SystemCanvasView::LibraryEntryDropped, this, &OrchestrationTab::OnLibraryEntry);
    connect(library_, &LibraryPanel::AddFmuRequested, this, [this] { ShowAddFmuDialog(NewNodePosition()); });
    connect(library_, &LibraryPanel::EntryActivated, this, [this](const QString& entry) { OnLibraryEntry(entry, NewNodePosition()); });
    properties_->SetEditHandler([this](const DocumentEdit& edit, const QString& label) { return ApplyPropertyEdit(edit, label); });
    properties_->SetPathAsker([this](const PathKind kind, const QString& title, const QString& start) { return path_asker_(kind, title, start); });
    connect(properties_, &PropertiesPanel::LocateFmuRequested, this, [this](const QString& component) { LocateFmu(component.toStdString()); });
    connect(properties_, &PropertiesPanel::UpdateNodeRequested, this, [this](const QString& component) { UpdateNode(component.toStdString()); });
    // A refused choice (combo, radio, check box) shows the document's value again.
    connect(properties_, &PropertiesPanel::EditRefused, this, &OrchestrationTab::UpdateProperties);
    connect(properties_, &PropertiesPanel::RecordAllRequested, this, [this](const QString& visualizer) { RecordVisualizedStreams(visualizer.toStdString()); });

    // The worker's results are handed to the GUI thread; events still queued when the tab is deleted are dropped.
    cache_ = std::make_unique<editor::FmuInterfaceCache>([this](const std::string& fmu, const editor::InterfaceResult& result) {
        QMetaObject::invokeMethod(this, [this, fmu, result] { OnInterfaceRead(fmu, result); }, Qt::QueuedConnection);
    });
    scene_->SetEditable(true);
    UpdateActions();
}

OrchestrationTab::~OrchestrationTab() {
    cache_.reset();
    // The scene is deleted with the children after this destructor; its last signals must not reach this tab.
    disconnect(scene_, nullptr, this, nullptr);
}

bool OrchestrationTab::OpenSystem(const QString& path) {
    if (locked_) {
        return false;
    }
    std::unique_ptr<editor::SystemEditor> system = ReadSystem(path);
    return system && ShowSystem(std::move(system));
}

std::unique_ptr<editor::SystemEditor> OrchestrationTab::ReadSystem(const QString& path) const {
    try {
        return std::make_unique<editor::SystemEditor>(editor::SystemEditor::Open(std::filesystem::u8path(path.toStdString()), *reporter_));
    } catch (const cosim::ConfigurationError&) {
        return nullptr;  // the problems were submitted to the reporter
    }
}

bool OrchestrationTab::ShowSystem(std::unique_ptr<editor::SystemEditor> system) {
    if (locked_ || !system) {
        return false;
    }
    system_ = std::move(system);
    mapping_ = editor::CanvasMapping {};
    geometry_edited_ = false;
    results_.clear();
    scene_->ClearSystem();
    RequestInterfaces();
    Refresh();
    fit_pending_ = true;
    FitWhenShown();
    emit DocumentChanged();
    return true;
}

bool OrchestrationTab::NewSystem() { return ShowSystem(std::make_unique<editor::SystemEditor>()); }

bool OrchestrationTab::Save() {
    if (!system_ || !system_->Path()) {
        return false;
    }
    try {
        system_->Save(*reporter_);
    } catch (const cosim::ReportedError& error) {
        reporter_->Submit(error.Report());
        return false;
    }
    // The document is unchanged: only the modified state and the menus follow.
    UpdateActions();
    emit DocumentChanged();
    return true;
}

bool OrchestrationTab::SaveAs(const QString& path) {
    if (!system_) {
        return false;
    }
    try {
        system_->SaveAs(std::filesystem::u8path(path.toStdString()), *reporter_);
    } catch (const cosim::ReportedError& error) {
        reporter_->Submit(error.Report());
        return false;
    }
    AfterChange();
    return true;
}

bool OrchestrationTab::IsModified() const { return system_ && system_->IsModified(); }

bool OrchestrationTab::IsUntitled() const { return system_ && !system_->Path(); }

QString OrchestrationTab::SystemPath() const {
    if (!system_) {
        return {};
    }
    const std::optional<std::filesystem::path>& path = system_->Path();
    return path ? Text(path->u8string()) : QString();
}

QString OrchestrationTab::DisplayName() const { return system_ ? Text(system_->DisplayName()) : QString(); }

const ssp::SsdDocument* OrchestrationTab::Document() const { return system_ ? &system_->Document() : nullptr; }

bool OrchestrationTab::InterfacesComplete() const {
    if (!system_) {
        return true;
    }
    const auto& components = system_->Document().components;
    return std::all_of(components.begin(), components.end(),
                       [this](const ssp::SsdComponent& component) { return component.kind != cosim::NodeKind::kFmu || results_.count(component.source) > 0; });
}

QString OrchestrationTab::StatusText() const {
    if (!system_) {
        return {};
    }
    return QStringLiteral("%1 - %2").arg(DisplayName(), Text(editor::SummaryText(editor::CountProblems(problems_))));
}

bool OrchestrationTab::AddFmu(const QString& fmu, const QPointF& scene_position) {
    if (locked_) {
        return false;
    }
    EnsureSystem();
    const std::string file = GenericAbsolute(fmu);
    // Read at once, so that the node has its ports; an FMU that cannot be read is added as well and shows its Error.
    const editor::InterfaceResult result = cache_->ReadNow(file);
    results_[file] = result;
    AddLibraryFmu(fmu);
    const fmi::FmuInterface fmu_interface = result.fmu_interface ? *result.fmu_interface : fmi::FmuInterface {};
    const editor::CanvasPoint position = mapping_.ToDocument(editor::CanvasPoint {FreePosition(scene_position).x(), FreePosition(scene_position).y()});
    const editor::CanvasSize size = mapping_.ToDocument(editor::kDefaultNodeSize);
    if (!ApplyGeometryEdit([&](const ssp::SsdDocument& document) { return editor::AddFmu(document, file, fmu_interface, position, size); }, tr("Add FMU"))) {
        return false;
    }
    scene_->SelectComponent(system_->Document().components.back().name);
    return true;
}

bool OrchestrationTab::AddBuiltIn(const cosim::NodeKind kind, const QPointF& scene_position) {
    if (locked_) {
        return false;
    }
    EnsureSystem();
    const QPointF free = FreePosition(scene_position);
    const editor::CanvasPoint position = mapping_.ToDocument(editor::CanvasPoint {free.x(), free.y()});
    const editor::CanvasSize size = mapping_.ToDocument(editor::kDefaultNodeSize);
    const std::string output_folder = kind == cosim::NodeKind::kTraceWriter ? OutputFolder() : std::string();
    QString label = tr("Add Trace Writer");
    if (kind == cosim::NodeKind::kVisualizer) {
        label = tr("Add Visualizer");
    } else if (kind == cosim::NodeKind::kTracePlayer) {
        label = tr("Add Trace Player");
    }
    if (!ApplyGeometryEdit([&](const ssp::SsdDocument& document) { return editor::AddBuiltIn(document, kind, position, size, output_folder); }, label)) {
        return false;
    }
    scene_->SelectComponent(system_->Document().components.back().name);
    return true;
}

bool OrchestrationTab::ConnectPorts(const cosim::PortRef& from, const cosim::PortRef& to) {
    const editor::InterfaceMap interfaces = Interfaces();
    return ApplyEdit([&](const ssp::SsdDocument& document) { return editor::Connect(document, interfaces, from, to); }, tr("Connect"));
}

bool OrchestrationTab::MoveNodes(const CanvasPositions& positions, const CanvasSizes& sizes) {
    CanvasPositions document_positions;
    CanvasSizes document_sizes;
    for (const auto& [name, position] : positions) {
        document_positions[name] = mapping_.ToDocument(position);
    }
    for (const auto& [name, size] : sizes) {
        document_sizes[name] = mapping_.ToDocument(size);
    }
    const QString label = positions.size() == 1 ? tr("Move %1").arg(Text(positions.begin()->first)) : tr("Move");
    if (!ApplyGeometryEdit([&](const ssp::SsdDocument& document) { return editor::Move(document, document_positions, document_sizes); }, label)) {
        Refresh();  // back to where the document has the nodes
        return false;
    }
    return true;
}

bool OrchestrationTab::MoveSelectedNodes(const QPointF& delta, const int sequence) {
    const std::vector<std::string> names = scene_->SelectedComponents();
    if (!system_ || locked_ || names.empty()) {
        return false;
    }
    CanvasPositions document_positions;
    CanvasSizes document_sizes;
    // One undo step per key sequence and selection (EditHistory merge key).
    std::string merge_key = "keyboard-move:" + std::to_string(sequence);
    for (const std::string& name : names) {
        const NodeItem* node = scene_->Node(name);
        if (node == nullptr) {
            continue;
        }
        const QPointF position = node->pos() + delta;
        document_positions[name] = mapping_.ToDocument(editor::CanvasPoint {position.x(), position.y()});
        document_sizes[name] = mapping_.ToDocument(editor::CanvasSize {node->Size().width(), node->Size().height()});
        merge_key += ":" + name;
    }
    const QString label = names.size() == 1 ? tr("Move %1").arg(Text(names.front())) : tr("Move");
    return ApplyGeometryEdit([&](const ssp::SsdDocument& document) { return editor::Move(document, document_positions, document_sizes); }, label, merge_key);
}

bool OrchestrationTab::DeleteSelection() {
    const std::vector<std::string> components = scene_->SelectedComponents();
    const std::vector<std::size_t> connections = scene_->SelectedConnections();
    if (components.empty() && connections.empty()) {
        return false;
    }
    return ApplyEdit([&](const ssp::SsdDocument& document) { return editor::Remove(document, components, connections); }, tr("Delete"));
}

bool OrchestrationTab::RenameComponent(const std::string& from, const std::string& to) {
    if (!ApplyEdit([&](const ssp::SsdDocument& document) { return editor::Rename(document, from, to); }, tr("Rename %1").arg(Text(from)))) {
        return false;
    }
    scene_->SelectComponent(to);
    return true;
}

void OrchestrationTab::RenameSelected() {
    const std::optional<std::string> name = scene_->SelectedComponent();
    if (!name || locked_) {
        return;
    }
    const std::optional<QString> answer = text_asker_(tr("Rename"), tr("New name of %1:").arg(Text(*name)), Text(*name));
    if (answer && *answer != Text(*name)) {
        RenameComponent(*name, answer->trimmed().toStdString());
    }
}

bool OrchestrationTab::UseAsGroundTruth(const std::string& visualizer, const std::string& input) {
    return ApplyEdit([&](const ssp::SsdDocument& document) { return editor::SetGroundTruthInput(document, visualizer, input); }, tr("Use as Ground-Truth Source"));
}

bool OrchestrationTab::DisconnectPort(const std::string& component, const std::string& port) {
    if (!system_) {
        return false;
    }
    std::vector<std::size_t> connections;
    const auto& all = system_->Document().connections;
    for (std::size_t index = 0; index < all.size(); ++index) {
        if ((all[index].from.node == component && all[index].from.port == port) || (all[index].to.node == component && all[index].to.port == port)) {
            connections.push_back(index);
        }
    }
    if (connections.empty()) {
        return false;
    }
    return ApplyEdit([&](const ssp::SsdDocument& document) { return editor::Remove(document, {}, connections); }, tr("Disconnect"));
}

bool OrchestrationTab::Undo() {
    if (!system_ || locked_ || !system_->Undo()) {
        return false;
    }
    AfterChange();
    return true;
}

bool OrchestrationTab::Redo() {
    if (!system_ || locked_ || !system_->Redo()) {
        return false;
    }
    AfterChange();
    return true;
}

void OrchestrationTab::SetTextAsker(TextAsker asker) { text_asker_ = std::move(asker); }

bool OrchestrationTab::ApplyEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key) { return !TryEdit(edit, label, merge_key).has_value(); }

bool OrchestrationTab::ApplyGeometryEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key) {
    // The scale stays from the first edit that writes positions with it; an edit that is refused does not count.
    const bool geometry_edited = geometry_edited_;
    geometry_edited_ = true;
    if (ApplyEdit(edit, label, merge_key)) {
        return true;
    }
    geometry_edited_ = geometry_edited;
    return false;
}

std::optional<QString> OrchestrationTab::TryEdit(const Edit& edit, const QString& label, const std::optional<std::string>& merge_key) {
    if (!system_ || locked_) {
        return locked_ ? tr("The system is running. Stop the run to edit it.") : tr("No system is open.");
    }
    try {
        if (!system_->Apply(edit, label.toStdString(), merge_key)) {
            return QString();  // nothing changed
        }
    } catch (const editor::EditError& error) {
        // Not a report: the user is still editing; the status bar says why.
        QString message = Text(error.what()) + QStringLiteral(" ") + Text(error.Hint());
        ShowMessage(message);
        return message;
    }
    ShowMessage(QString());
    AfterChange();
    return std::nullopt;
}

QString OrchestrationTab::ApplyPropertyEdit(const DocumentEdit& edit, const QString& label) {
    const std::optional<std::string> selected = scene_->SelectedComponent();
    std::set<std::string> before;
    if (system_) {
        for (const auto& component : system_->Document().components) {
            before.insert(component.name);
        }
    }
    const std::optional<QString> problem = TryEdit(edit, label);
    // A component renamed in the panel stays selected under its new name.
    if (!problem && selected && editor::FindComponent(system_->Document(), *selected) == nullptr) {
        std::vector<std::string> added;
        for (const auto& component : system_->Document().components) {
            if (before.count(component.name) == 0) {
                added.push_back(component.name);
            }
        }
        if (added.size() == 1) {
            scene_->SelectComponent(added.front());
        }
    }
    // An edit that changes nothing (e.g. the same value again) is no problem for the field that made it.
    return problem.value_or(QString());
}

bool OrchestrationTab::RecordOutput(const std::string& component, const std::string& port) {
    if (!system_ || locked_) {
        return false;
    }
    const QPointF free = FreePosition(RightOf(component));
    const editor::CanvasPoint position = mapping_.ToDocument(editor::CanvasPoint {free.x(), free.y()});
    const editor::CanvasSize size = mapping_.ToDocument(editor::kDefaultNodeSize);
    const editor::InterfaceMap interfaces = Interfaces();
    const std::string folder = OutputFolder();
    const cosim::PortRef output {component, port};
    if (!ApplyGeometryEdit([&](const ssp::SsdDocument& document) { return editor::RecordOutput(document, interfaces, output, position, size, folder); },
                           tr("Record %1").arg(Text(port)))) {
        return false;
    }
    scene_->SelectComponent(system_->Document().components.back().name);
    return true;
}

bool OrchestrationTab::RecordVisualizedStreams(const std::string& visualizer) {
    if (!system_ || locked_) {
        return false;
    }
    const QPointF free = FreePosition(RightOf(visualizer));
    const editor::CanvasPoint position = mapping_.ToDocument(editor::CanvasPoint {free.x(), free.y()});
    const editor::CanvasSize size = mapping_.ToDocument(editor::kDefaultNodeSize);
    const editor::InterfaceMap interfaces = Interfaces();
    const std::string folder = OutputFolder();
    const bool geometry_edited = geometry_edited_;
    geometry_edited_ = true;
    const std::optional<QString> problem =
        TryEdit([&](const ssp::SsdDocument& document) { return editor::RecordVisualizedStreams(document, interfaces, visualizer, position, size, folder); },
                tr("Record All Visualized Streams"));
    if (!problem) {
        return true;
    }
    geometry_edited_ = geometry_edited;
    if (problem->isEmpty()) {
        ShowMessage(tr("Every stream the visualizer shows is recorded already."));
    }
    return false;
}

std::optional<cosim::PortRef> OrchestrationTab::SelectedOutput() const {
    if (!system_) {
        return std::nullopt;
    }
    const ssp::SsdDocument& document = system_->Document();
    if (const auto connection = scene_->SelectedConnection(); connection && *connection < document.connections.size()) {
        return document.connections[*connection].from;
    }
    const std::optional<std::string> name = scene_->SelectedComponent();
    const ssp::SsdComponent* component = name ? editor::FindComponent(document, *name) : nullptr;
    if (component == nullptr) {
        return std::nullopt;
    }
    std::optional<cosim::PortRef> output;
    for (const ssp::SsdPort& port : component->ports) {
        if (port.direction != ssp::PortDirection::kOutput) {
            continue;
        }
        if (output) {
            return std::nullopt;  // more than one: the user chooses with the port's context menu
        }
        output = cosim::PortRef {component->name, port.name};
    }
    return output;
}

const ssp::SsdComponent* OrchestrationTab::VisualizerComponent() const {
    if (!system_) {
        return nullptr;
    }
    const auto& components = system_->Document().components;
    const auto found = std::find_if(components.begin(), components.end(), [](const ssp::SsdComponent& component) { return component.kind == cosim::NodeKind::kVisualizer; });
    return found == components.end() ? nullptr : &*found;
}

bool OrchestrationTab::RecordSelectedOutput() {
    const std::optional<cosim::PortRef> output = SelectedOutput();
    if (!output) {
        ShowMessage(tr("Select a connection or a node with one output to record it."));
        return false;
    }
    return RecordOutput(output->node, output->port);
}

bool OrchestrationTab::RecordAllVisualizedStreams() {
    const ssp::SsdComponent* visualizer = VisualizerComponent();
    if (visualizer == nullptr) {
        ShowMessage(tr("The system has no visualizer."));
        return false;
    }
    return RecordVisualizedStreams(visualizer->name);
}

bool OrchestrationTab::UpdateNode(const std::string& component) {
    if (!system_) {
        return false;
    }
    const ssp::SsdComponent* found = editor::FindComponent(system_->Document(), component);
    const auto result = found != nullptr ? results_.find(found->source) : results_.end();
    if (result == results_.end() || !result->second.fmu_interface) {
        ShowMessage(tr("The FMU of %1 cannot be read; locate it first.").arg(Text(component)));
        return false;
    }
    const std::shared_ptr<const fmi::FmuInterface> fmu_interface = result->second.fmu_interface;
    return ApplyEdit([&](const ssp::SsdDocument& document) { return editor::ReloadInterface(document, component, *fmu_interface); }, tr("Update %1").arg(Text(component)));
}

bool OrchestrationTab::LocateFmu(const std::string& component) {
    if (!system_ || locked_) {
        return false;
    }
    const ssp::SsdComponent* found = editor::FindComponent(system_->Document(), component);
    const QString start = found != nullptr ? QFileInfo(Text(found->source)).absolutePath() : QString();
    const QString fmu = path_asker_(PathKind::kFmu, tr("Locate FMU of %1").arg(Text(component)), start);
    return !fmu.isEmpty() && SetFmuFile(component, fmu);
}

bool OrchestrationTab::SetFmuFile(const std::string& component, const QString& fmu) {
    const std::string file = GenericAbsolute(fmu);
    if (!ApplyEdit([&](const ssp::SsdDocument& document) { return editor::SetFmuSource(document, component, file); }, tr("Locate FMU of %1").arg(Text(component)))) {
        return false;
    }
    AddLibraryFmu(fmu);
    return true;
}

QPointF OrchestrationTab::RightOf(const std::string& component) const {
    const NodeItem* node = scene_->Node(component);
    if (node == nullptr) {
        return NewNodePosition();
    }
    return node->pos() + QPointF(node->Size().width() + editor::kLayoutColumnGap, 0.0);
}

void OrchestrationTab::AfterChange() {
    RequestInterfaces();
    Refresh();
    emit DocumentChanged();
}

void OrchestrationTab::ShowMessage(const QString& message) {
    last_message_ = message;
    emit StatusMessage(message);
}

void OrchestrationTab::EnsureSystem() {
    if (!system_) {
        NewSystem();
    }
}

void OrchestrationTab::SetLocked(const bool locked) {
    locked_ = locked;
    banner_->setVisible(locked);
    scene_->SetEditable(!locked);
    view_->SetDropsAllowed(!locked);
    library_->setEnabled(!locked);
    properties_->SetEditable(!locked);
    UpdateProperties();
    UpdateActions();
}

void OrchestrationTab::SetPathAsker(PathAsker asker) { path_asker_ = std::move(asker); }

void OrchestrationTab::SetSettings(QSettings* settings) {
    settings_ = settings;
    recent_fmus_ = settings_ != nullptr ? LoadRecentFmus(*settings_) : QStringList();
    library_->SetRecentFmus(recent_fmus_);
    for (const QString& fmu : recent_fmus_) {
        cache_->Request(fmu.toStdString());
    }
}

void OrchestrationTab::SetBundledFmus(const QStringList& fmus) {
    library_->SetBundledFmus(fmus);
    for (const QString& fmu : fmus) {
        cache_->Request(fmu.toStdString());
    }
}

void OrchestrationTab::AddLibraryFmu(const QString& path) {
    const QString fmu = Text(GenericAbsolute(path));
    recent_fmus_ = WithRecentFmu(recent_fmus_, fmu);
    if (settings_ != nullptr) {
        SaveRecentFmus(*settings_, recent_fmus_);
    }
    library_->SetRecentFmus(recent_fmus_);
    if (const auto known = cache_->FindResult(fmu.toStdString())) {
        OnInterfaceRead(fmu.toStdString(), *known);
    }
    cache_->Request(fmu.toStdString());
}

void OrchestrationTab::ShowProblems() {
    RequestInterfaces();
    if (problems_dialog_ == nullptr) {
        problems_dialog_ = new ProblemsDialog(this);
    }
    problems_dialog_->SetProblems(problems_);
    problems_dialog_->show();
    problems_dialog_->raise();
    problems_dialog_->activateWindow();
}

void OrchestrationTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    UpdateActions();
    FitWhenShown();
}

void OrchestrationTab::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    UpdateActions();
}

void OrchestrationTab::OnInterfaceRead(const std::string& fmu, const editor::InterfaceResult& result) {
    if (result.fmu_interface) {
        const fmi::FmuInterface& fmu_interface = *result.fmu_interface;
        if (const auto known = fmi::FindKnownBundledFmu(fmu_interface.model_name, fmu_interface.model_identifier)) {
            library_->DescribeFmu(Text(fmu), LibraryDescription(*known), ViewText(known->display_name));
        } else {
            library_->DescribeFmu(Text(fmu), Text(fmu_interface.model_name));
        }
    }
    if (!system_) {
        return;
    }
    const auto& components = system_->Document().components;
    const bool used = std::any_of(components.begin(), components.end(),
                                  [&fmu](const ssp::SsdComponent& component) { return component.kind == cosim::NodeKind::kFmu && component.source == fmu; });
    if (used) {
        results_[fmu] = result;
        Refresh();
    }
}

void OrchestrationTab::OnLibraryEntry(const QString& entry, const QPointF& scene_position) {
    if (const auto kind = LibraryPanel::KindOfEntry(entry)) {
        AddBuiltIn(*kind, scene_position);
        return;
    }
    const QString fmu = LibraryPanel::FmuOfEntry(entry);
    if (!fmu.isEmpty()) {
        AddFmu(fmu, scene_position);
    }
}

void OrchestrationTab::RequestInterfaces() {
    if (!system_) {
        return;
    }
    for (const auto& component : system_->Document().components) {
        if (component.kind != cosim::NodeKind::kFmu || component.source.empty()) {
            continue;
        }
        // Known and unchanged files are not read again and give no callback: their last result applies at once.
        if (const auto known = cache_->FindResult(component.source)) {
            results_[component.source] = *known;
        }
        cache_->Request(component.source);
    }
}

editor::InterfaceMap OrchestrationTab::Interfaces() const {
    editor::InterfaceMap interfaces;
    for (const auto& [fmu, result] : results_) {
        if (result.fmu_interface) {
            interfaces[fmu] = result.fmu_interface;
        }
    }
    return interfaces;
}

std::string OrchestrationTab::OutputFolder() const {
    if (!system_) {
        return {};
    }
    const std::optional<std::filesystem::path>& path = system_->Path();
    if (!path) {
        return {};  // set it in the trace writer's properties, or once the system is saved
    }
    return editor::DefaultOutputFolder(*path);
}

void OrchestrationTab::Refresh() {
    if (!system_) {
        problems_.clear();
        scene_->ClearSystem();
        properties_->Clear();
    } else {
        const ssp::SsdDocument& document = system_->Document();
        const editor::InterfaceMap interfaces = Interfaces();
        // The scale follows the nodes' sizes until the first edit that writes positions with it; afterwards it stays, so
        // that those positions keep their meaning and nothing jumps (edits of values do not freeze it).
        if (!geometry_edited_) {
            mapping_ = editor::ChooseCanvasMapping(document, scene_->MeasureNodes(document, interfaces));
        }
        problems_ = editor::CollectProblems(document, results_, system_->Source());
        scene_->ShowSystem(document, interfaces, problems_, mapping_);  // emits selectionChanged(), which updates the properties
    }
    if (problems_dialog_ != nullptr && problems_dialog_->isVisible()) {
        problems_dialog_->SetProblems(problems_);
    }
    UpdateActions();
    emit ProblemsChanged();
}

void OrchestrationTab::UpdateProperties() {
    if (!system_) {
        properties_->Clear();
        return;
    }
    const ssp::SsdDocument& document = system_->Document();
    const editor::InterfaceMap interfaces = Interfaces();
    const std::optional<std::filesystem::path>& path = system_->Path();
    properties_->SetBaseDirectory(path ? path->parent_path() : std::filesystem::path());
    if (const auto name = scene_->SelectedComponent()) {
        if (const ssp::SsdComponent* component = editor::FindComponent(document, *name)) {
            const auto result = results_.find(component->source);
            properties_->ShowComponent(document, *component, result == results_.end() ? std::nullopt : std::optional<editor::InterfaceResult>(result->second), interfaces,
                                       problems_);
            return;
        }
    }
    if (const auto connection = scene_->SelectedConnection()) {
        properties_->ShowConnection(document, *connection, interfaces, problems_);
        return;
    }
    properties_->ShowSystem(document, SystemPath(), problems_);
}

void OrchestrationTab::UpdateActions() {
    run_action_->setEnabled(system_ != nullptr && !locked_);
    stop_action_->setEnabled(locked_);
    check_configuration_action_->setEnabled(system_ != nullptr);
    // Editing works on the visible canvas only, so that no shortcut changes a system the user does not see.
    const bool editable = system_ != nullptr && !locked_ && isVisible();
    const std::optional<std::string> undo = system_ ? system_->UndoLabel() : std::nullopt;
    const std::optional<std::string> redo = system_ ? system_->RedoLabel() : std::nullopt;
    undo_action_->setText(undo ? tr("&Undo %1").arg(Text(*undo)) : tr("&Undo"));
    undo_action_->setEnabled(editable && undo.has_value());
    redo_action_->setText(redo ? tr("&Redo %1").arg(Text(*redo)) : tr("&Redo"));
    redo_action_->setEnabled(editable && redo.has_value());
    const bool selected = !scene_->selectedItems().isEmpty();
    delete_action_->setEnabled(editable && selected);
    rename_action_->setEnabled(editable && scene_->SelectedComponent().has_value());
    select_all_action_->setEnabled(editable && !scene_->Nodes().empty());
    record_output_action_->setEnabled(editable && SelectedOutput().has_value());
    const ssp::SsdComponent* visualizer = VisualizerComponent();
    record_all_action_->setEnabled(editable && visualizer != nullptr && !visualizer->ports.empty());
}

void OrchestrationTab::FitWhenShown() {
    // The view knows its size only once it is laid out and shown.
    QTimer::singleShot(0, this, [this] {
        if (fit_pending_ && view_->isVisible()) {
            fit_pending_ = false;
            view_->FitAll();
        }
    });
}

void OrchestrationTab::ShowAddFmuDialog(const QPointF& scene_position) {
    const QString path = QFileDialog::getOpenFileName(this, tr("Add FMU"), QString(), tr("FMUs (*.fmu)"));
    if (!path.isEmpty()) {
        AddFmu(path, scene_position);
    }
}

QPointF OrchestrationTab::NewNodePosition() const { return view_->VisibleCenter() - QPointF(editor::kDefaultNodeSize.width / 2.0, editor::kDefaultNodeSize.height / 2.0); }

QPointF OrchestrationTab::FreePosition(const QPointF& scene_position) const {
    // A node added again and again at one point (double-clicks in the library) is moved on along the diagonal.
    QPointF position = scene_position;
    const auto taken = [this](const QPointF& point) {
        const auto& nodes = scene_->Nodes();
        return std::any_of(nodes.begin(), nodes.end(),
                           [&point](const NodeItem* node) { return std::abs(node->pos().x() - point.x()) < kSamePlace && std::abs(node->pos().y() - point.y()) < kSamePlace; });
    };
    while (taken(position)) {
        position += QPointF(design_tokens::kGridSpacing, design_tokens::kGridSpacing);
    }
    return position;
}

}  // namespace vecosim::gui
