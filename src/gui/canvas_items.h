// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_CANVAS_ITEMS_H_
#define VECOSIM_GUI_CANVAS_ITEMS_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QFont>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QPainterPath>

#include "cosim/system_model.h"
#include "editor/system_view.h"
#include "report/report.h"

namespace vecosim::gui {

/// What a node of the orchestration canvas shows.
struct NodeContent {
    std::string name;                              ///< Component name.
    cosim::NodeKind kind = cosim::NodeKind::kFmu;  ///< FMU or built-in.
    std::string rate;                              ///< Step size and rate, editor::RateText().
    std::vector<editor::PortView> ports;           ///< One row per logical OSMP port.
    std::optional<report::Severity> severity;      ///< The worst problem of the node; none without problems.
    std::string problems;                          ///< The problems as text for the tooltip; empty without problems.
};

/// How a port or node is marked while a connection is dragged.
enum class DropHighlight : std::uint8_t {
    kNone,          ///< No connection is dragged, or the item is not a possible end.
    kCompatible,    ///< The connection can end here: marked with the accent color.
    kIncompatible,  ///< The connection cannot end here: dimmed.
};

/**
 * @brief A port row of a node: the area that shows the port's tooltip (name, message type, ground-truth marker) and the
 * drop target of a dragged connection. The node draws the row; this item draws only the highlight while a connection
 * is dragged.
 */
class PortItem : public QGraphicsItem {
   public:
    /// QGraphicsItem::type() of port items.
    static constexpr int kType = UserType + 2;

    /**
     * @brief Creates the row area as a child of its node.
     * @param port The port.
     * @param area The row area in the node's coordinates.
     * @param anchor The center of the port's handle in the node's coordinates.
     * @param parent The node.
     */
    PortItem(editor::PortView port, const QRectF& area, const QPointF& anchor, QGraphicsItem* parent);

    [[nodiscard]] QRectF boundingRect() const override;

    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    [[nodiscard]] int type() const override { return kType; }

    /// @return The port shown in this row.
    [[nodiscard]] const editor::PortView& Port() const { return port_; }

    /// @return The center of the port's handle, where a connection is started, in scene coordinates.
    [[nodiscard]] QPointF AnchorInScene() const { return mapToScene(anchor_); }

    /**
     * @brief Marks the row while a connection is dragged.
     * @param highlight The mark.
     */
    void SetHighlight(DropHighlight highlight);

    /// @return The mark.
    [[nodiscard]] DropHighlight Highlight() const { return highlight_; }

   private:
    editor::PortView port_;
    QRectF area_;
    QPointF anchor_;
    DropHighlight highlight_ = DropHighlight::kNone;
};

/**
 * @brief A node of the orchestration canvas: a header with the name, the kind and the rate, a problem badge, and one
 * row per logical OSMP port, first the inputs with their handle on the left, then the outputs with their handle on the
 * right. Colors come from the scene's palette
 * when painting, so a palette change only needs a repaint.
 */
class NodeItem : public QGraphicsItem {
   public:
    /// QGraphicsItem::type() of node items.
    static constexpr int kType = UserType + 1;

    /**
     * @brief Creates a node and its port rows.
     * @param content What the node shows.
     * @param font The scene's font, which the size is measured with.
     */
    NodeItem(NodeContent content, QFont font);

    /**
     * @brief Measures the size a node will have, for the layout before it is created.
     * @param content What the node shows.
     * @param font The font.
     * @return The size.
     */
    static QSizeF MeasureSize(const NodeContent& content, const QFont& font);

    /// @return The painted area, including the keyboard focus ring.
    [[nodiscard]] QRectF boundingRect() const override;
    /// @return The area that takes clicks and the rubber band: the node with its port handles, without the focus ring.
    [[nodiscard]] QPainterPath shape() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    [[nodiscard]] int type() const override { return kType; }

    /// @return What the node shows.
    [[nodiscard]] const NodeContent& Content() const { return content_; }

    /// @return The node's size.
    [[nodiscard]] QSizeF Size() const { return size_; }

    /**
     * @brief Returns where connections attach to a port, in scene coordinates.
     * @param direction The port's direction.
     * @param port The port name.
     * @return The center of the port's handle; no value for an unknown port.
     */
    [[nodiscard]] std::optional<QPointF> PortAnchor(ssp::PortDirection direction, const std::string& port) const;

    /// @return The port rows, in the order of the ports.
    [[nodiscard]] std::vector<PortItem*> PortItems() const;

    /**
     * @brief Finds a port row.
     * @param direction The port's direction.
     * @param port The port name.
     * @return The row, or nullptr.
     */
    [[nodiscard]] PortItem* FindPortItem(ssp::PortDirection direction, const std::string& port) const;

    /**
     * @brief Marks the whole node while a connection is dragged, for nodes that take a connection anywhere on their
     * body (the visualizer's free input, a trace writer).
     * @param highlight The mark.
     */
    void SetHighlight(DropHighlight highlight);

    /// @return The mark.
    [[nodiscard]] DropHighlight Highlight() const { return highlight_; }

   private:
    struct Metrics;
    static Metrics Measure(const NodeContent& content, const QFont& font);
    void PaintPorts(QPainter& painter, const QPalette& palette) const;

    NodeContent content_;
    QFont font_;
    QSizeF size_;
    qreal header_height_ = 0.0;
    DropHighlight highlight_ = DropHighlight::kNone;
    std::map<std::pair<ssp::PortDirection, std::string>, QPointF> anchors_;  ///< Port handle centers in node coordinates.
};

/**
 * @brief A connection of the orchestration canvas: a cubic Bezier curve from an output to an input, selectable, drawn
 * in the problem color if a problem concerns it.
 */
class ConnectionItem : public QGraphicsPathItem {
   public:
    /// QGraphicsItem::type() of connection items.
    static constexpr int kType = UserType + 3;

    /**
     * @brief Creates the connection.
     * @param index Index into ssp::SsdDocument::connections.
     * @param from Start (the output's anchor) in scene coordinates.
     * @param to End (the input's anchor) in scene coordinates.
     * @param severity Its worst problem; none without problems.
     */
    ConnectionItem(std::size_t index, const QPointF& from, const QPointF& to, std::optional<report::Severity> severity);

    [[nodiscard]] QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;
    [[nodiscard]] QPainterPath shape() const override;

    [[nodiscard]] int type() const override { return kType; }

    /// @return Index into ssp::SsdDocument::connections.
    [[nodiscard]] std::size_t Index() const { return index_; }

    /// @return The worst problem of the connection; none without problems.
    [[nodiscard]] std::optional<report::Severity> Severity() const { return severity_; }

    /**
     * @brief Moves the ends, e.g. while a node is dragged.
     * @param from Start (the output's anchor) in scene coordinates.
     * @param to End (the input's anchor) in scene coordinates.
     */
    void SetEnds(const QPointF& from, const QPointF& to);

    /**
     * @brief Returns the curve of a connection between two anchors.
     * @param from Start in scene coordinates.
     * @param to End in scene coordinates.
     * @return The cubic Bezier curve with horizontal tangents at both ends.
     */
    static QPainterPath Curve(const QPointF& from, const QPointF& to);

   private:
    std::size_t index_;
    std::optional<report::Severity> severity_;
    QPainterPath shape_;  ///< The line widened to kConnectionHitWidth: what selects it and bounds its painting.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_CANVAS_ITEMS_H_
