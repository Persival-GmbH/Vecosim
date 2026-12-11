// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/system_scene.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QEvent>
#include <QGraphicsPathItem>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneMouseEvent>
#include <QLineF>
#include <QPainter>
#include <QSignalBlocker>

#include "editor/system_checks.h"
#include "gui/canvas_items.h"
#include "gui/design_tokens.h"

namespace vecosim::gui {

namespace {

// Free space around the system, so that it can be panned a little beyond its edges.
constexpr qreal kSceneMargin = 200.0;

// The preview of a dragged connection is drawn above the nodes.
constexpr qreal kPreviewZ = 2.0;

ssp::PortDirection Opposite(const ssp::PortDirection direction) { return direction == ssp::PortDirection::kInput ? ssp::PortDirection::kOutput : ssp::PortDirection::kInput; }

// The item as one of the canvas item classes, or nullptr if it is another one.
template <typename Item>
Item* As(QGraphicsItem* item) {
    if (item == nullptr || item->type() != Item::kType) {
        return nullptr;
    }
    return static_cast<Item*>(item);  // NOLINT(cppcoreguidelines-pro-type-static-cast-downcast): checked by type()
}

NodeItem* AsNode(QGraphicsItem* item) { return As<NodeItem>(item); }

PortItem* AsPort(QGraphicsItem* item) { return As<PortItem>(item); }

ConnectionItem* AsConnection(QGraphicsItem* item) { return As<ConnectionItem>(item); }

const NodeItem* NodeOf(const PortItem& port) { return AsNode(port.parentItem()); }

}  // namespace

SystemScene::SystemScene(QObject* parent) : QGraphicsScene(parent) {}

void SystemScene::ClearSystem() {
    EndConnectionDrag();
    press_positions_.clear();
    nodes_.clear();
    connections_.clear();
    clear();
    setSceneRect(QRectF());
    shown_ = false;
}

void SystemScene::SetEditable(const bool editable) {
    editable_ = editable;
    if (!editable) {
        EndConnectionDrag();
        press_positions_.clear();
    }
    for (NodeItem* node : nodes_) {
        node->setFlag(QGraphicsItem::ItemIsMovable, editable_);
    }
}

CanvasSizes SystemScene::MeasureNodes(const ssp::SsdDocument& document, const editor::InterfaceMap& interfaces) const {
    CanvasSizes sizes;
    for (const auto& component : document.components) {
        NodeContent content;
        content.name = component.name;
        content.kind = component.kind;
        content.rate = editor::RateText(component, editor::InterfaceOf(component, interfaces));
        content.ports = editor::PortViews(document, component, interfaces);
        const QSizeF size = NodeItem::MeasureSize(content, font());
        sizes[component.name] = editor::CanvasSize {size.width(), size.height()};
    }
    return sizes;
}

void SystemScene::ShowSystem(const ssp::SsdDocument& document, const editor::InterfaceMap& interfaces, const std::vector<editor::SystemProblem>& problems,
                             const editor::CanvasMapping& mapping) {
    document_ = document;
    interfaces_ = interfaces;
    problems_ = problems;
    mapping_ = mapping;
    Rebuild();
}

void SystemScene::Rebuild() {
    const std::vector<std::string> selected_components = SelectedComponents();
    const std::vector<std::size_t> selected_connections = SelectedConnections();
    const NodeItem* focused = AsNode(focusItem());
    const std::string focused_name = focused != nullptr ? focused->Content().name : std::string();
    {
        // One selectionChanged() at the end instead of one per removed item.
        const QSignalBlocker blocker(this);
        ClearSystem();
        shown_ = true;

        std::vector<NodeContent> contents;
        CanvasSizes sizes;
        for (const auto& component : document_.components) {
            NodeContent content;
            content.name = component.name;
            content.kind = component.kind;
            content.rate = editor::RateText(component, editor::InterfaceOf(component, interfaces_));
            content.ports = editor::PortViews(document_, component, interfaces_);
            const auto component_problems = editor::ProblemsOfComponent(problems_, component.name);
            content.severity = editor::WorstSeverity(component_problems);
            content.problems = editor::ProblemsText(component_problems);
            const QSizeF size = NodeItem::MeasureSize(content, font());
            sizes[component.name] = editor::CanvasSize {size.width(), size.height()};
            contents.push_back(std::move(content));
        }
        const CanvasPositions positions = editor::NodePositions(document_, sizes, mapping_);
        for (auto& content : contents) {
            const editor::CanvasPoint position = positions.at(content.name);
            auto* node = new NodeItem(std::move(content), font());  // owned by the scene
            node->setPos(position.x, position.y);
            node->setFlag(QGraphicsItem::ItemIsMovable, editable_);
            node->setFlag(QGraphicsItem::ItemIsFocusable);
            addItem(node);
            nodes_.push_back(node);
        }
        for (std::size_t index = 0; index < document_.connections.size(); ++index) {
            const auto& connection = document_.connections[index];
            const NodeItem* from = Node(connection.from.node);
            const NodeItem* to = Node(connection.to.node);
            const auto start = from != nullptr ? from->PortAnchor(ssp::PortDirection::kOutput, connection.from.port) : std::nullopt;
            const auto end = to != nullptr ? to->PortAnchor(ssp::PortDirection::kInput, connection.to.port) : std::nullopt;
            if (!start || !end) {
                continue;  // reported by the validation; nothing to draw
            }
            const auto connection_problems = editor::ProblemsOfConnection(problems_, index);
            auto* item = new ConnectionItem(index, *start, *end, editor::WorstSeverity(connection_problems));  // owned by the scene
            QString tool_tip = QString::fromStdString(connection.from.node + "." + connection.from.port + " -> " + connection.to.node + "." + connection.to.port);
            const std::string type = editor::PortMessageType(document_, interfaces_, connection.from);
            if (!type.empty()) {
                tool_tip += QStringLiteral(" (") + QString::fromStdString(type) + QStringLiteral(")");
            }
            if (!connection_problems.empty()) {
                tool_tip += QStringLiteral("\n") + QString::fromStdString(editor::ProblemsText(connection_problems));
            }
            item->setToolTip(tool_tip);
            addItem(item);
            connections_.push_back(item);
        }
        for (const std::string& name : selected_components) {
            if (NodeItem* node = Node(name)) {
                node->setSelected(true);
            }
        }
        for (ConnectionItem* connection : connections_) {
            if (std::find(selected_connections.begin(), selected_connections.end(), connection->Index()) != selected_connections.end()) {
                connection->setSelected(true);
            }
        }
        if (NodeItem* node = focused_name.empty() ? nullptr : Node(focused_name)) {
            setFocusItem(node, Qt::OtherFocusReason);
        }
    }
    // Outside the blocker: the view follows sceneRectChanged() with its scroll range.
    setSceneRect(itemsBoundingRect().adjusted(-kSceneMargin, -kSceneMargin, kSceneMargin, kSceneMargin));
    emit selectionChanged();
}

NodeItem* SystemScene::Node(const std::string& name) const {
    for (NodeItem* node : nodes_) {
        if (node->Content().name == name) {
            return node;
        }
    }
    return nullptr;
}

std::optional<std::string> SystemScene::SelectedComponent() const {
    const QList<QGraphicsItem*> items = selectedItems();
    if (items.size() != 1 || items.constFirst()->type() != NodeItem::kType) {
        return std::nullopt;
    }
    return AsNode(items.constFirst())->Content().name;
}

std::optional<std::size_t> SystemScene::SelectedConnection() const {
    const QList<QGraphicsItem*> items = selectedItems();
    if (items.size() != 1 || items.constFirst()->type() != ConnectionItem::kType) {
        return std::nullopt;
    }
    return AsConnection(items.constFirst())->Index();
}

std::vector<std::string> SystemScene::SelectedComponents() const {
    std::vector<std::string> names;
    for (const NodeItem* node : nodes_) {
        if (node->isSelected()) {
            names.push_back(node->Content().name);
        }
    }
    return names;
}

std::vector<std::size_t> SystemScene::SelectedConnections() const {
    std::vector<std::size_t> indices;
    for (const ConnectionItem* connection : connections_) {
        if (connection->isSelected()) {
            indices.push_back(connection->Index());
        }
    }
    return indices;
}

void SystemScene::SelectComponent(const std::string& name) {
    clearSelection();
    if (NodeItem* node = Node(name)) {
        node->setSelected(true);
    }
}

void SystemScene::SelectConnection(const std::size_t index) {
    clearSelection();
    for (ConnectionItem* connection : connections_) {
        if (connection->Index() == index) {
            connection->setSelected(true);
        }
    }
}

void SystemScene::SelectAll() {
    QSignalBlocker blocker(this);
    for (NodeItem* node : nodes_) {
        node->setSelected(true);
    }
    for (ConnectionItem* connection : connections_) {
        connection->setSelected(true);
    }
    blocker.unblock();
    emit selectionChanged();
}

NodeItem* SystemScene::FocusNextNode(const bool forward) {
    if (nodes_.empty()) {
        return nullptr;
    }
    std::vector<NodeItem*> order = nodes_;
    std::stable_sort(order.begin(), order.end(),
                     [](const NodeItem* lhs, const NodeItem* rhs) { return lhs->pos().x() != rhs->pos().x() ? lhs->pos().x() < rhs->pos().x() : lhs->pos().y() < rhs->pos().y(); });
    const NodeItem* current = AsNode(focusItem());
    if (current == nullptr) {
        const std::vector<std::string> selected = SelectedComponents();
        current = selected.empty() ? nullptr : Node(selected.front());
    }
    const auto found = std::find(order.begin(), order.end(), current);
    const std::size_t count = order.size();
    std::size_t index = forward ? 0 : count - 1;
    if (found != order.end()) {
        const auto position = static_cast<std::size_t>(found - order.begin());
        index = forward ? (position + 1) % count : (position + count - 1) % count;
    }
    NodeItem* next = order[index];
    SelectComponent(next->Content().name);
    setFocusItem(next, forward ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return next;
}

void SystemScene::drawBackground(QPainter* painter, const QRectF& rect) {
    // The canvas: the window color with a grid of points (design tokens).
    painter->fillRect(rect, palette().color(QPalette::Window));
    const qreal spacing = design_tokens::kGridSpacing;
    painter->setPen(QPen(design_tokens::GridColor(palette()), design_tokens::kGridPointSize));
    const auto first_column = static_cast<long long>(std::floor(rect.left() / spacing));
    const auto last_column = static_cast<long long>(std::ceil(rect.right() / spacing));
    const auto first_row = static_cast<long long>(std::floor(rect.top() / spacing));
    const auto last_row = static_cast<long long>(std::ceil(rect.bottom() / spacing));
    for (long long column = first_column; column <= last_column; ++column) {
        for (long long row = first_row; row <= last_row; ++row) {
            painter->drawPoint(QPointF(static_cast<qreal>(column) * spacing, static_cast<qreal>(row) * spacing));
        }
    }
}

void SystemScene::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    press_positions_.clear();
    pointer_moved_ = false;
    if (event->button() == Qt::LeftButton && editable_) {
        if (const PortItem* port = PortHandleAt(event->scenePos())) {
            StartConnection(*port);
            event->accept();
            return;
        }
    }
    QGraphicsScene::mousePressEvent(event);
    if (event->button() == Qt::LeftButton && editable_) {
        for (const NodeItem* node : nodes_) {
            press_positions_[node->Content().name] = node->pos();
        }
    }
}

void SystemScene::mouseMoveEvent(QGraphicsSceneMouseEvent* event) {
    if (drag_) {
        UpdateConnection(event->scenePos());
        event->accept();
        return;
    }
    // When the view scrolls, it replays the last mouse event as a move at the same screen point, e.g. when the
    // properties panel gets wider for the node just pressed and narrows the canvas. Qt drags the pressed nodes by the
    // scroll distance then, which turned a plain click into a move. Nodes follow only the pointer itself.
    if (!press_positions_.empty() && !pointer_moved_) {
        if (event->screenPos() == event->buttonDownScreenPos(Qt::LeftButton)) {
            event->accept();
            return;
        }
        pointer_moved_ = true;
    }
    QGraphicsScene::mouseMoveEvent(event);
    if (!press_positions_.empty()) {
        UpdateConnectionPaths();
    }
}

void SystemScene::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    if (drag_ && event->button() == Qt::LeftButton) {
        FinishConnection(event->scenePos());
        event->accept();
        return;
    }
    QGraphicsScene::mouseReleaseEvent(event);
    if (event->button() != Qt::LeftButton || press_positions_.empty()) {
        return;
    }
    CanvasPositions moved;
    CanvasSizes sizes;
    for (const NodeItem* node : nodes_) {
        const auto start = press_positions_.find(node->Content().name);
        if (start != press_positions_.end() && start->second != node->pos()) {
            moved[node->Content().name] = editor::CanvasPoint {node->pos().x(), node->pos().y()};
            sizes[node->Content().name] = editor::CanvasSize {node->Size().width(), node->Size().height()};
        }
    }
    press_positions_.clear();
    // Emitted last: the receiver rebuilds the scene and deletes every item, which nothing here uses afterwards.
    if (!moved.empty()) {
        emit NodesMoved(moved, sizes);  // the tab rebuilds the scene from the edited document
    }
}

void SystemScene::contextMenuEvent(QGraphicsSceneContextMenuEvent* event) {
    CanvasTarget target;
    for (QGraphicsItem* item : items(event->scenePos())) {
        if (const PortItem* port = AsPort(item)) {
            target.kind = CanvasTarget::Kind::kPort;
            target.component = NodeOf(*port)->Content().name;
            target.port = port->Port().name;
            target.direction = port->Port().direction;
            break;
        }
        if (NodeItem* node = AsNode(item)) {
            target.kind = CanvasTarget::Kind::kNode;
            target.component = node->Content().name;
            if (!node->isSelected()) {
                SelectComponent(target.component);
            }
            break;
        }
        if (ConnectionItem* connection = AsConnection(item)) {
            target.kind = CanvasTarget::Kind::kConnection;
            target.connection = connection->Index();
            if (!connection->isSelected()) {
                SelectConnection(target.connection);
            }
            break;
        }
    }
    event->accept();
    emit ContextMenuRequested(target, event->screenPos(), event->scenePos());
}

bool SystemScene::event(QEvent* event) {
    const bool handled = QGraphicsScene::event(event);
    // Nodes are measured with the font: a new font needs new nodes, not only a repaint.
    if (event->type() == QEvent::FontChange && shown_) {
        Rebuild();
    }
    return handled;
}

PortItem* SystemScene::PortHandleAt(const QPointF& position) const {
    for (QGraphicsItem* item : items(position)) {
        PortItem* port = AsPort(item);
        if (port != nullptr && QLineF(port->AnchorInScene(), position).length() <= design_tokens::kPortHitRadius) {
            return port;
        }
    }
    return nullptr;
}

std::optional<cosim::PortRef> SystemScene::BodyTarget(const ConnectionDrag& drag, const NodeItem& node) const {
    if (drag.direction != ssp::PortDirection::kOutput) {
        return std::nullopt;
    }
    const ssp::SsdComponent* component = editor::FindComponent(document_, node.Content().name);
    if (component == nullptr) {
        return std::nullopt;
    }
    switch (component->kind) {
        case cosim::NodeKind::kVisualizer:
            return cosim::PortRef {component->name, editor::FreeVisualizerInput(*component)};
        case cosim::NodeKind::kTraceWriter:
            return cosim::PortRef {component->name, std::string(ssp::kTraceWriterInput)};
        case cosim::NodeKind::kTracePlayer:  // no inputs
        case cosim::NodeKind::kFmu:
            break;
    }
    return std::nullopt;
}

std::optional<SystemScene::DropTarget> SystemScene::TargetAt(const ConnectionDrag& drag, const QPointF& position) const {
    for (QGraphicsItem* item : items(position)) {
        if (PortItem* port = AsPort(item)) {
            if (port->Port().direction == Opposite(drag.direction)) {
                return DropTarget {port, cosim::PortRef {NodeOf(*port)->Content().name, port->Port().name}};
            }
            continue;
        }
        if (NodeItem* node = AsNode(item)) {
            if (const auto port = BodyTarget(drag, *node)) {
                return DropTarget {node, *port};
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::pair<cosim::PortRef, cosim::PortRef> SystemScene::Oriented(const ConnectionDrag& drag, const cosim::PortRef& end) {
    if (drag.direction == ssp::PortDirection::kOutput) {
        return {drag.start, end};
    }
    return {end, drag.start};
}

void SystemScene::StartConnection(const PortItem& port) {
    clearSelection();
    ConnectionDrag drag;
    drag.start = cosim::PortRef {NodeOf(port)->Content().name, port.Port().name};
    drag.direction = port.Port().direction;
    drag.anchor = port.AnchorInScene();
    drag.preview = addPath(ConnectionItem::Curve(drag.anchor, drag.anchor), QPen(palette().color(QPalette::Highlight), design_tokens::kConnectionWidth, Qt::DashLine));
    drag.preview->setZValue(kPreviewZ);
    // Mark every possible end, and dim the others.
    const auto mark = [this, &drag](QGraphicsItem* item, const cosim::PortRef& end) {
        const auto [from, to] = Oriented(drag, end);
        const editor::ConnectCheck check = editor::CanConnect(document_, interfaces_, from, to);
        if (!check.allowed) {
            drag.refused[item] = check.reason;
        }
        return check.allowed ? DropHighlight::kCompatible : DropHighlight::kIncompatible;
    };
    for (NodeItem* node : nodes_) {
        for (PortItem* row : node->PortItems()) {
            if (row->Port().direction == Opposite(drag.direction)) {
                row->SetHighlight(mark(row, cosim::PortRef {node->Content().name, row->Port().name}));
            }
        }
        if (const auto body = BodyTarget(drag, *node)) {
            node->SetHighlight(mark(node, *body));
        }
    }
    drag_ = std::move(drag);
}

void SystemScene::UpdateConnection(const QPointF& position) {
    if (!drag_) {
        return;
    }
    const ConnectionDrag& drag = *drag_;
    drag.preview->setPath(drag.direction == ssp::PortDirection::kOutput ? ConnectionItem::Curve(drag.anchor, position) : ConnectionItem::Curve(position, drag.anchor));
    const auto target = TargetAt(drag, position);
    const auto refused = target ? drag.refused.find(target->item) : drag.refused.end();
    emit StatusMessage(refused != drag.refused.end() ? QString::fromStdString(refused->second) : QString());
}

void SystemScene::FinishConnection(const QPointF& position) {
    if (!drag_) {
        return;
    }
    const ConnectionDrag& drag = *drag_;
    const auto target = TargetAt(drag, position);
    std::optional<std::string> reason;
    std::pair<cosim::PortRef, cosim::PortRef> ends;
    if (target) {
        const auto refused = drag.refused.find(target->item);
        if (refused != drag.refused.end()) {
            reason = refused->second;
        }
        ends = Oriented(drag, target->port);
    }
    EndConnectionDrag();
    // Emitted last, after the drag ended: the receiver may rebuild the scene and delete every item.
    if (!target) {
        emit StatusMessage(QString());
    } else if (reason) {
        emit StatusMessage(QString::fromStdString(*reason));
    } else {
        emit ConnectRequested(ends.first, ends.second);  // the tab rebuilds the scene from the edited document
    }
}

void SystemScene::EndConnectionDrag() {
    if (!drag_) {
        return;
    }
    delete drag_->preview;  // NOLINT(cppcoreguidelines-owning-memory): owned by the scene, which removes it on deletion
    drag_.reset();
    for (NodeItem* node : nodes_) {
        node->SetHighlight(DropHighlight::kNone);
        for (PortItem* row : node->PortItems()) {
            row->SetHighlight(DropHighlight::kNone);
        }
    }
}

void SystemScene::UpdateConnectionPaths() {
    for (ConnectionItem* item : connections_) {
        const auto& connection = document_.connections.at(item->Index());
        const NodeItem* from = Node(connection.from.node);
        const NodeItem* to = Node(connection.to.node);
        if (from != nullptr && to != nullptr) {
            const auto start = from->PortAnchor(ssp::PortDirection::kOutput, connection.from.port);
            const auto end = to->PortAnchor(ssp::PortDirection::kInput, connection.to.port);
            if (start && end) {
                item->SetEnds(*start, *end);
            }
        }
    }
}

}  // namespace vecosim::gui
