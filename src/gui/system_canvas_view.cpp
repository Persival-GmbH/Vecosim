// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/system_canvas_view.h"

#include <algorithm>
#include <cmath>

#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollBar>
#include <QUrl>
#include <QWheelEvent>

#include "gui/canvas_items.h"
#include "gui/library_panel.h"
#include "gui/system_scene.h"

namespace vecosim::gui {

namespace {

// Zoom step of one wheel notch (120 units of angle delta).
constexpr double kWheelZoomStep = 1.15;
constexpr double kWheelNotch = 120.0;
// Free space around the system when fitting it, in view pixels.
constexpr int kFitMargin = 24;

// The `.fmu` files of a drop; empty if anything else is dropped as well.
QStringList DroppedFmus(const QMimeData* mime_data) {
    QStringList files;
    if (mime_data == nullptr || !mime_data->hasUrls()) {
        return files;
    }
    for (const QUrl& url : mime_data->urls()) {
        const QString file = url.toLocalFile();
        if (!file.endsWith(QStringLiteral(".fmu"), Qt::CaseInsensitive)) {
            return {};
        }
        files.append(file);
    }
    return files;
}

}  // namespace

SystemCanvasView::SystemCanvasView(QGraphicsScene* scene, QWidget* parent) : QGraphicsView(scene, parent) {
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setDragMode(QGraphicsView::RubberBandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setFocusPolicy(Qt::StrongFocus);
    SyncSceneStyle();
}

QPointF SystemCanvasView::VisibleCenter() const { return mapToScene(viewport()->rect().center()); }

bool SystemCanvasView::Accepts(const QMimeData* mime_data) const {
    return drops_allowed_ && mime_data != nullptr && (mime_data->hasFormat(LibraryPanel::kMimeType) || !DroppedFmus(mime_data).isEmpty());
}

void SystemCanvasView::dragEnterEvent(QDragEnterEvent* event) {
    if (Accepts(event->mimeData())) {
        event->acceptProposedAction();
    } else {
        event->ignore();  // e.g. a system or trace file: the main window opens it
    }
}

void SystemCanvasView::dragMoveEvent(QDragMoveEvent* event) {
    if (Accepts(event->mimeData())) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void SystemCanvasView::dropEvent(QDropEvent* event) {
    if (!Accepts(event->mimeData())) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    const QPointF position = mapToScene(event->position().toPoint());
    if (event->mimeData()->hasFormat(LibraryPanel::kMimeType)) {
        emit LibraryEntryDropped(QString::fromUtf8(event->mimeData()->data(LibraryPanel::kMimeType)), position);
    } else {
        emit FmusDropped(DroppedFmus(event->mimeData()), position);
    }
}

double SystemCanvasView::Zoom() const { return transform().m11(); }

void SystemCanvasView::SetZoom(const double zoom) {
    const double clamped = std::clamp(zoom, kMinimumZoom, kMaximumZoom);
    const ViewportAnchor anchor = transformationAnchor();
    setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    setTransform(QTransform::fromScale(clamped, clamped));
    setTransformationAnchor(anchor);
}

void SystemCanvasView::FitAll() {
    if (scene() == nullptr || scene()->items().isEmpty()) {
        SetZoom(1.0);
        return;
    }
    const QRectF bounds = scene()->itemsBoundingRect();
    const QRect area = viewport()->rect().adjusted(kFitMargin, kFitMargin, -kFitMargin, -kFitMargin);
    if (bounds.isEmpty() || area.width() <= 0 || area.height() <= 0) {
        SetZoom(1.0);
        centerOn(bounds.center());
        return;
    }
    const double zoom = std::min({static_cast<double>(area.width()) / bounds.width(), static_cast<double>(area.height()) / bounds.height(), 1.0});
    SetZoom(zoom);
    centerOn(bounds.center());
}

void SystemCanvasView::wheelEvent(QWheelEvent* event) {
    const double notches = event->angleDelta().y() / kWheelNotch;
    if (notches == 0.0) {
        QGraphicsView::wheelEvent(event);
        return;
    }
    const double zoom = std::clamp(Zoom() * std::pow(kWheelZoomStep, notches), kMinimumZoom, kMaximumZoom);
    const double factor = zoom / Zoom();
    scale(factor, factor);  // around the cursor (AnchorUnderMouse)
    event->accept();
}

void SystemCanvasView::mousePressEvent(QMouseEvent* event) {
    ++move_sequence_;
    if (event->button() == Qt::MiddleButton) {
        pan_start_ = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void SystemCanvasView::mouseMoveEvent(QMouseEvent* event) {
    if (pan_start_) {
        const QPoint position = event->position().toPoint();
        const QPoint delta = position - *pan_start_;
        pan_start_ = position;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void SystemCanvasView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton && pan_start_) {
        pan_start_.reset();
        viewport()->unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

bool SystemCanvasView::event(QEvent* event) {
    // Tab is taken here, before QGraphicsView hands it to the scene's own item focus chain or QWidget moves the focus.
    if (event->type() == QEvent::KeyPress && HandleTab(*static_cast<QKeyEvent*>(event))) {  // NOLINT(cppcoreguidelines-pro-type-static-cast-downcast): checked by type()
        event->accept();
        return true;
    }
    return QGraphicsView::event(event);
}

bool SystemCanvasView::HandleTab(const QKeyEvent& event) {
    const bool tab = event.key() == Qt::Key_Tab || event.key() == Qt::Key_Backtab;
    if (!tab) {
        return false;
    }
    if (event.modifiers().testFlag(Qt::ControlModifier) || event.modifiers().testFlag(Qt::AltModifier)) {
        return false;  // e.g. Ctrl+Tab, which switches the main window's tabs
    }
    const bool backward = event.key() == Qt::Key_Backtab || event.modifiers().testFlag(Qt::ShiftModifier);
    auto* system_scene = qobject_cast<SystemScene*>(scene());
    const NodeItem* node = system_scene != nullptr ? system_scene->FocusNextNode(!backward) : nullptr;
    if (node == nullptr) {
        return false;  // nothing to cycle through: the focus moves on as usual
    }
    ++move_sequence_;  // moves of another node, even with the same selection later, are another undo step
    ensureVisible(node, kFitMargin, kFitMargin);
    return true;
}

bool SystemCanvasView::HandleArrow(const QKeyEvent& event) {
    QPointF direction;
    switch (event.key()) {
        case Qt::Key_Left:
            direction = QPointF(-1.0, 0.0);
            break;
        case Qt::Key_Right:
            direction = QPointF(1.0, 0.0);
            break;
        case Qt::Key_Up:
            direction = QPointF(0.0, -1.0);
            break;
        case Qt::Key_Down:
            direction = QPointF(0.0, 1.0);
            break;
        default:
            return false;
    }
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    if (modifiers != Qt::NoModifier && modifiers != Qt::ShiftModifier) {
        return false;
    }
    const auto* system_scene = qobject_cast<const SystemScene*>(scene());
    if (system_scene == nullptr || !system_scene->IsEditable() || system_scene->IsConnecting() || QGuiApplication::mouseButtons() != Qt::NoButton ||
        system_scene->SelectedComponents().empty()) {
        return false;  // the view scrolls
    }
    emit MoveRequested(direction * (modifiers == Qt::ShiftModifier ? kLargeKeyboardStep : kKeyboardStep), move_sequence_);
    return true;
}

void SystemCanvasView::keyPressEvent(QKeyEvent* event) {
    if (HandleArrow(*event)) {
        event->accept();
        return;
    }
    // Any other key ends a sequence of arrow keys; modifiers alone do not (Shift is pressed before Shift+Arrow).
    const int key = event->key();
    if (key != Qt::Key_Shift && key != Qt::Key_Control && key != Qt::Key_Alt && key != Qt::Key_Meta) {
        ++move_sequence_;
    }
    if (key == Qt::Key_F && event->modifiers() == Qt::NoModifier) {
        FitAll();
        event->accept();
        return;
    }
    if (key == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && scene() != nullptr && !scene()->selectedItems().isEmpty()) {
        scene()->clearSelection();
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void SystemCanvasView::focusOutEvent(QFocusEvent* event) {
    ++move_sequence_;
    QGraphicsView::focusOutEvent(event);
}

void SystemCanvasView::changeEvent(QEvent* event) {
    QGraphicsView::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        SyncSceneStyle();
    }
}

void SystemCanvasView::SyncSceneStyle() {
    if (scene() == nullptr) {
        return;
    }
    scene()->setPalette(palette());
    scene()->setFont(font());
    scene()->update();
}

}  // namespace vecosim::gui
