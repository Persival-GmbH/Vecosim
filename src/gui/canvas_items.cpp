// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/canvas_items.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QFontMetricsF>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPathStroker>
#include <QStyle>
#include <QStyleOptionGraphicsItem>

#include "gui/design_tokens.h"

namespace vecosim::gui {

namespace {

namespace tokens = design_tokens;

// Text shown in front of a visualizer's ground-truth input.
const QString kGroundTruthMarker = QStringLiteral("GT");

QFont BoldFont(const QFont& font) {
    QFont bold = font;
    bold.setBold(true);
    return bold;
}

QFont SmallFont(const QFont& font) {
    QFont small = font;
    if (font.pointSizeF() > 0) {
        small.setPointSizeF(font.pointSizeF() * tokens::kSmallFontScale);
    } else if (font.pixelSize() > 0) {
        small.setPixelSize(std::max(1, static_cast<int>(font.pixelSize() * tokens::kSmallFontScale)));
    }
    return small;
}

QPalette PaletteOf(const QGraphicsItem& item) { return item.scene() != nullptr ? item.scene()->palette() : QPalette(); }

QString HeaderDetail(const NodeContent& content) { return QString::fromStdString(editor::KindName(content.kind) + "  " + content.rate); }

QString PortToolTip(const editor::PortView& port) {
    QString text = QString::fromStdString(port.name);
    if (!port.message_type.empty()) {
        text += QStringLiteral(" - ") + QString::fromStdString(port.message_type);
    }
    if (port.ground_truth) {
        text += QObject::tr(" (ground-truth source of the 3D view)");
    }
    if (!port.connected) {
        text += QObject::tr(" (not connected)");
    }
    return text;
}

qreal PillWidth(const QFontMetricsF& small) { return small.horizontalAdvance(kGroundTruthMarker) + tokens::kSpacing; }

// The mark of a possible end of a dragged connection: a ring in the accent color around the handle (none for a whole
// node), or the area dimmed with the window color.
void PaintHighlight(QPainter& painter, const QPalette& palette, const DropHighlight highlight, const QRectF& area, const std::optional<QPointF>& anchor) {
    switch (highlight) {
        case DropHighlight::kNone:
            return;
        case DropHighlight::kCompatible:
            if (anchor) {
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QPen(palette.color(QPalette::Highlight), tokens::kSelectedBorderWidth));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(*anchor, tokens::kPortRadius + tokens::kSelectedBorderWidth, tokens::kPortRadius + tokens::kSelectedBorderWidth);
            }
            return;
        case DropHighlight::kIncompatible: {
            QColor dim = palette.color(QPalette::Window);
            dim.setAlphaF(tokens::kDimmedAlpha);
            painter.fillRect(area, dim);
            return;
        }
    }
}

}  // namespace

PortItem::PortItem(editor::PortView port, const QRectF& area, const QPointF& anchor, QGraphicsItem* parent)
    : QGraphicsItem(parent), port_(std::move(port)), area_(area), anchor_(anchor) {
    setToolTip(PortToolTip(port_));
    setAcceptHoverEvents(true);
}

QRectF PortItem::boundingRect() const {
    // The row and the ring around the handle, which reaches beyond the node's edge.
    const qreal ring = tokens::kPortRadius + 2.0 * tokens::kSelectedBorderWidth;
    return area_.united(QRectF(anchor_ - QPointF(ring, ring), QSizeF(2.0 * ring, 2.0 * ring)));
}

void PortItem::SetHighlight(const DropHighlight highlight) {
    if (highlight_ != highlight) {
        highlight_ = highlight;
        update();
    }
}

void PortItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* /*option*/, QWidget* /*widget*/) {
    // The node draws the row; this item draws only the mark of a dragged connection.
    PaintHighlight(*painter, PaletteOf(*this), highlight_, area_, anchor_);
}

struct NodeItem::Metrics {
    QSizeF size;
    qreal header_height = 0.0;
};

NodeItem::Metrics NodeItem::Measure(const NodeContent& content, const QFont& font) {
    const QFontMetricsF bold(BoldFont(font));
    const QFontMetricsF small(SmallFont(font));
    const QFontMetricsF normal(font);
    qreal input_width = 0.0;
    qreal output_width = 0.0;
    std::size_t inputs = 0;
    std::size_t outputs = 0;
    for (const auto& port : content.ports) {
        qreal width = normal.horizontalAdvance(QString::fromStdString(port.name));
        if (!port.message_type.empty()) {
            width += tokens::kSpacing / 2.0 + small.horizontalAdvance(QString::fromStdString(port.message_type));
        }
        if (port.ground_truth) {
            width += PillWidth(small) + tokens::kSpacing / 2.0;
        }
        if (port.direction == ssp::PortDirection::kInput) {
            input_width = std::max(input_width, width);
            ++inputs;
        } else {
            output_width = std::max(output_width, width);
            ++outputs;
        }
    }
    const qreal header_width =
        std::max(bold.horizontalAdvance(QString::fromStdString(content.name)) + 2.0 * tokens::kBadgeRadius + tokens::kSpacing, small.horizontalAdvance(HeaderDetail(content)));
    // Inputs and outputs have rows of their own (inputs first), so a node is as wide as its widest label.
    const qreal ports_width = std::max(input_width, output_width) + tokens::kSpacing + tokens::kPortRadius;
    Metrics metrics;
    metrics.header_height = tokens::kSpacing * 1.5 + bold.height() + small.height();
    const auto rows = static_cast<qreal>(std::max<std::size_t>(inputs + outputs, 1));
    metrics.size = QSizeF(std::max({tokens::kNodeMinimumWidth, header_width + 2.0 * tokens::kSpacing, ports_width + 2.0 * tokens::kSpacing}),
                          metrics.header_height + rows * tokens::kPortRowHeight + tokens::kSpacing);
    return metrics;
}

QSizeF NodeItem::MeasureSize(const NodeContent& content, const QFont& font) { return Measure(content, font).size; }

NodeItem::NodeItem(NodeContent content, QFont font) : content_(std::move(content)), font_(std::move(font)) {
    const Metrics metrics = Measure(content_, font_);
    size_ = metrics.size;
    header_height_ = metrics.header_height;
    setFlag(ItemIsSelectable);
    setAcceptHoverEvents(true);
    QString tool_tip = QString::fromStdString(content_.name + " (" + editor::KindName(content_.kind) + ")");
    if (!content_.problems.empty()) {
        tool_tip += QStringLiteral("\n") + QString::fromStdString(content_.problems);
    }
    setToolTip(tool_tip);

    // Rows: the inputs first, then the outputs, each in port order.
    const auto inputs = static_cast<std::size_t>(
        std::count_if(content_.ports.begin(), content_.ports.end(), [](const editor::PortView& port) { return port.direction == ssp::PortDirection::kInput; }));
    std::size_t input_row = 0;
    std::size_t output_row = inputs;
    for (const auto& port : content_.ports) {
        const bool input = port.direction == ssp::PortDirection::kInput;
        const std::size_t row = input ? input_row++ : output_row++;
        const qreal top = header_height_ + tokens::kSpacing / 2.0 + static_cast<qreal>(row) * tokens::kPortRowHeight;
        const QPointF anchor(input ? 0.0 : size_.width(), top + tokens::kPortRowHeight / 2.0);
        anchors_[{port.direction, port.name}] = anchor;
        const QRectF area(-tokens::kPortRadius, top, size_.width() + 2.0 * tokens::kPortRadius, tokens::kPortRowHeight);
        new PortItem(port, area, anchor, this);  // owned by this node (Qt's parent-child ownership)
    }
}

QRectF NodeItem::boundingRect() const {
    const qreal margin = std::max(tokens::kSelectedBorderWidth, tokens::kFocusRingOffset + tokens::kFocusRingWidth);
    return {-tokens::kPortRadius - margin, -margin, size_.width() + 2.0 * (tokens::kPortRadius + margin), size_.height() + 2.0 * margin};
}

QPainterPath NodeItem::shape() const {
    const qreal margin = tokens::kSelectedBorderWidth;
    QPainterPath path;
    path.addRect(-tokens::kPortRadius - margin, -margin, size_.width() + 2.0 * (tokens::kPortRadius + margin), size_.height() + 2.0 * margin);
    return path;
}

std::optional<QPointF> NodeItem::PortAnchor(const ssp::PortDirection direction, const std::string& port) const {
    const auto found = anchors_.find({direction, port});
    if (found == anchors_.end()) {
        return std::nullopt;
    }
    return mapToScene(found->second);
}

PortItem* NodeItem::FindPortItem(const ssp::PortDirection direction, const std::string& port) const {
    for (PortItem* item : PortItems()) {
        if (item->Port().direction == direction && item->Port().name == port) {
            return item;
        }
    }
    return nullptr;
}

void NodeItem::SetHighlight(const DropHighlight highlight) {
    if (highlight_ != highlight) {
        highlight_ = highlight;
        update();
    }
}

std::vector<PortItem*> NodeItem::PortItems() const {
    std::vector<PortItem*> items;
    for (QGraphicsItem* child : childItems()) {
        if (child->type() == PortItem::kType) {
            items.push_back(static_cast<PortItem*>(child));  // NOLINT(cppcoreguidelines-pro-type-static-cast-downcast): checked by type()
        }
    }
    return items;
}

void NodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* /*widget*/) {
    const QPalette palette = PaletteOf(*this);
    const QRectF body(QPointF(0.0, 0.0), size_);
    painter->setRenderHint(QPainter::Antialiasing);

    // Body and header: the palette's base, the header with a little text mixed in (design tokens).
    painter->setPen(Qt::NoPen);
    painter->setBrush(palette.color(QPalette::Base));
    painter->drawRoundedRect(body, tokens::kCornerRadius, tokens::kCornerRadius);
    QPainterPath header;
    header.addRoundedRect(QRectF(0.0, 0.0, size_.width(), header_height_ + tokens::kCornerRadius), tokens::kCornerRadius, tokens::kCornerRadius);
    QPainterPath header_clip;
    header_clip.addRect(QRectF(0.0, 0.0, size_.width(), header_height_));
    painter->setBrush(design_tokens::HeaderColor(palette));
    painter->drawPath(header.intersected(header_clip));
    painter->setPen(QPen(design_tokens::BorderColor(palette), tokens::kBorderWidth));
    painter->drawLine(QPointF(0.0, header_height_), QPointF(size_.width(), header_height_));

    const QFont bold = BoldFont(font_);
    const QFont small = SmallFont(font_);
    const QFontMetricsF bold_metrics(bold);
    const QFontMetricsF small_metrics(small);
    painter->setFont(bold);
    painter->setPen(palette.color(QPalette::Text));
    painter->drawText(QPointF(tokens::kSpacing, tokens::kSpacing * 0.75 + bold_metrics.ascent()), QString::fromStdString(content_.name));
    painter->setFont(small);
    painter->setPen(palette.color(QPalette::PlaceholderText));
    painter->drawText(QPointF(tokens::kSpacing, tokens::kSpacing * 0.75 + bold_metrics.height() + small_metrics.ascent()), HeaderDetail(content_));

    // Problem badge: a circle in the severity color with "!".
    if (content_.severity) {
        const QPointF center(size_.width() - tokens::kSpacing - tokens::kBadgeRadius, tokens::kSpacing * 0.75 + bold_metrics.height() / 2.0);
        const QRectF badge(center - QPointF(tokens::kBadgeRadius, tokens::kBadgeRadius), QSizeF(2.0 * tokens::kBadgeRadius, 2.0 * tokens::kBadgeRadius));
        painter->setPen(Qt::NoPen);
        painter->setBrush(design_tokens::SeverityColor(palette, *content_.severity));
        painter->drawEllipse(badge);
        painter->setFont(bold);
        painter->setPen(palette.color(QPalette::Base));
        painter->drawText(badge, Qt::AlignCenter, QStringLiteral("!"));
    }

    PaintPorts(*painter, palette);

    // Border: text mixed into the base, or the highlight when selected or when a dragged connection can end here.
    painter->setBrush(Qt::NoBrush);
    const bool accent = isSelected() || highlight_ == DropHighlight::kCompatible;
    painter->setPen(accent ? QPen(palette.color(QPalette::Highlight), tokens::kSelectedBorderWidth) : QPen(design_tokens::BorderColor(palette), tokens::kBorderWidth));
    painter->drawRoundedRect(body, tokens::kCornerRadius, tokens::kCornerRadius);
    if (highlight_ == DropHighlight::kIncompatible) {
        PaintHighlight(*painter, palette, highlight_, body, std::nullopt);
    }
    // Keyboard focus: a dashed ring in the highlight color around the node while the canvas has the focus.
    if (option != nullptr && option->state.testFlag(QStyle::State_HasFocus)) {
        const qreal offset = tokens::kFocusRingOffset;
        painter->setPen(QPen(palette.color(QPalette::Highlight), tokens::kFocusRingWidth, Qt::DashLine));
        painter->drawRoundedRect(body.adjusted(-offset, -offset, offset, offset), tokens::kCornerRadius + offset, tokens::kCornerRadius + offset);
    }
}

void NodeItem::PaintPorts(QPainter& painter, const QPalette& palette) const {
    const QFont small = SmallFont(font_);
    const QFontMetricsF normal_metrics(font_);
    const QFontMetricsF small_metrics(small);
    const QColor text = palette.color(QPalette::Text);
    for (const auto& port : content_.ports) {
        const QPointF anchor = anchors_.at({port.direction, port.name});
        const bool input = port.direction == ssp::PortDirection::kInput;
        // Handle: filled when connected, hollow otherwise.
        painter.setPen(QPen(text, tokens::kBorderWidth));
        painter.setBrush(port.connected ? QBrush(text) : QBrush(palette.color(QPalette::Base)));
        painter.drawEllipse(anchor, tokens::kPortRadius, tokens::kPortRadius);

        const QString name = QString::fromStdString(port.name);
        const QString type = QString::fromStdString(port.message_type);
        const qreal name_width = normal_metrics.horizontalAdvance(name);
        const qreal type_width = type.isEmpty() ? 0.0 : tokens::kSpacing / 2.0 + small_metrics.horizontalAdvance(type);
        const qreal pill_width = port.ground_truth ? PillWidth(small_metrics) + tokens::kSpacing / 2.0 : 0.0;
        const qreal total = pill_width + name_width + type_width;
        qreal x = input ? tokens::kPortRadius + tokens::kSpacing : size_.width() - tokens::kPortRadius - tokens::kSpacing - total;
        const qreal baseline = anchor.y() + normal_metrics.ascent() / 2.0 - normal_metrics.descent() / 2.0;

        if (port.ground_truth) {
            // The visualizer's ground-truth input: a highlighted "GT" marker.
            const QRectF pill(x, anchor.y() - small_metrics.height() / 2.0, PillWidth(small_metrics), small_metrics.height());
            painter.setPen(Qt::NoPen);
            painter.setBrush(palette.color(QPalette::Highlight));
            painter.drawRoundedRect(pill, small_metrics.height() / 2.0, small_metrics.height() / 2.0);
            painter.setFont(small);
            painter.setPen(palette.color(QPalette::HighlightedText));
            painter.drawText(pill, Qt::AlignCenter, kGroundTruthMarker);
            x += pill_width;
        }
        painter.setFont(font_);
        painter.setPen(text);
        painter.drawText(QPointF(x, baseline), name);
        if (!type.isEmpty()) {
            painter.setFont(small);
            painter.setPen(palette.color(QPalette::PlaceholderText));
            painter.drawText(QPointF(x + name_width + tokens::kSpacing / 2.0, baseline), type);
        }
    }
}

ConnectionItem::ConnectionItem(const std::size_t index, const QPointF& from, const QPointF& to, const std::optional<report::Severity> severity)
    : index_(index), severity_(severity) {
    SetEnds(from, to);
    setFlag(ItemIsSelectable);
    setZValue(-1.0);  // below the nodes
}

QPainterPath ConnectionItem::Curve(const QPointF& from, const QPointF& to) {
    QPainterPath path(from);
    // Horizontal tangents at both ends, as outputs are on the right and inputs on the left of their nodes.
    const qreal pull = std::max(std::abs(to.x() - from.x()) / 2.0, 4.0 * tokens::kSpacing);
    path.cubicTo(from + QPointF(pull, 0.0), to - QPointF(pull, 0.0), to);
    return path;
}

void ConnectionItem::SetEnds(const QPointF& from, const QPointF& to) {
    prepareGeometryChange();
    const QPainterPath path = Curve(from, to);
    setPath(path);
    // The area that selects the connection, wider than the line; it also bounds what is painted.
    QPainterPathStroker stroker;
    stroker.setWidth(tokens::kConnectionHitWidth);
    shape_ = stroker.createStroke(path);
}

QRectF ConnectionItem::boundingRect() const { return shape_.boundingRect(); }

QPainterPath ConnectionItem::shape() const { return shape_; }

void ConnectionItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* /*option*/, QWidget* /*widget*/) {
    const QPalette palette = PaletteOf(*this);
    QColor color = palette.color(QPalette::WindowText);
    if (severity_) {
        color = design_tokens::SeverityColor(palette, *severity_);
    }
    if (isSelected()) {
        color = palette.color(QPalette::Highlight);
    }
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(color, isSelected() ? tokens::kSelectedBorderWidth : tokens::kConnectionWidth));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path());
}

}  // namespace vecosim::gui
