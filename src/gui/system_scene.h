// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SYSTEM_SCENE_H_
#define VECOSIM_GUI_SYSTEM_SCENE_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QGraphicsScene>
#include <QPoint>
#include <QPointF>
#include <QString>

#include "cosim/system_model.h"
#include "editor/system_layout.h"
#include "editor/system_problems.h"
#include "editor/system_view.h"
#include "ssp/ssd_document.h"

class QGraphicsPathItem;

namespace vecosim::gui {

class ConnectionItem;
class NodeItem;
class PortItem;

/// Top-left corners of nodes on the canvas, by component name.
using CanvasPositions = std::map<std::string, editor::CanvasPoint>;

/// Drawn sizes of nodes, by component name.
using CanvasSizes = std::map<std::string, editor::CanvasSize>;

/// What a context menu of the canvas was opened on.
struct CanvasTarget {
    /// The kind of item.
    enum class Kind : std::uint8_t {
        kCanvas,      ///< The empty canvas.
        kNode,        ///< A node.
        kPort,        ///< A port row of a node.
        kConnection,  ///< A connection.
    };
    Kind kind = Kind::kCanvas;                                  ///< The kind.
    std::string component;                                      ///< The node, for kNode and kPort.
    std::string port;                                           ///< The port, for kPort.
    ssp::PortDirection direction = ssp::PortDirection::kInput;  ///< The port's direction, for kPort.
    std::size_t connection = 0;                                 ///< Index into ssp::SsdDocument::connections, for kConnection.
};

/**
 * @brief The graphics scene of the orchestration canvas: one node per component and one connection item per OSMP
 * connection of a system.
 *
 * The scene is rebuilt from the document with ShowSystem() and never changes the document itself: user actions are
 * requests (NodesMoved(), ConnectRequested(), ContextMenuRequested()) that the Orchestration tab turns into edits.
 * Positions come from the SSD's geometry, scaled by the document's editor::CanvasMapping, or the automatic
 * layout (editor::NodePositions()). The selection survives a rebuild (by component name and connection index). Items
 * take their colors from the scene's palette when painting, which the view keeps equal to its own; a font
 * change measures the nodes again.
 *
 * While editable (SetEditable()), nodes are dragged with the left mouse button and a connection is dragged from a port
 * handle to a port of the other direction, or onto the visualizer or a trace writer: possible ends are highlighted,
 * the others dimmed, and the reason why a hovered end is not possible is sent with StatusMessage().
 */
class SystemScene : public QGraphicsScene {
    Q_OBJECT

   public:
    /**
     * @brief Creates an empty scene.
     * @param parent Optional Qt parent.
     */
    explicit SystemScene(QObject* parent = nullptr);

    /**
     * @brief Shows a system, replacing what was shown.
     * @param document The system.
     * @param interfaces The FMU interfaces read so far (message types of the ports).
     * @param problems The system's problems (badges and tooltips).
     * @param mapping The scale of the document's geometry.
     */
    void ShowSystem(const ssp::SsdDocument& document, const editor::InterfaceMap& interfaces, const std::vector<editor::SystemProblem>& problems,
                    const editor::CanvasMapping& mapping = {});

    /**
     * @brief Measures the nodes a system would have with the scene's font, e.g. to choose its editor::CanvasMapping.
     * @param document The system.
     * @param interfaces The FMU interfaces read so far.
     * @return The drawn size per component name.
     */
    [[nodiscard]] CanvasSizes MeasureNodes(const ssp::SsdDocument& document, const editor::InterfaceMap& interfaces) const;

    /// @brief Removes everything.
    void ClearSystem();

    /**
     * @brief Allows or forbids moving nodes and dragging connections (not while a run is active).
     * @param editable Whether the system may be edited.
     */
    void SetEditable(bool editable);

    /// @return Whether the system may be edited.
    [[nodiscard]] bool IsEditable() const { return editable_; }

    /// @return The nodes, in component order.
    [[nodiscard]] const std::vector<NodeItem*>& Nodes() const { return nodes_; }

    /// @return The connections, in document order (connections between unknown ports are left out).
    [[nodiscard]] const std::vector<ConnectionItem*>& Connections() const { return connections_; }

    /**
     * @brief Finds a node.
     * @param name The component name.
     * @return The node, or nullptr.
     */
    [[nodiscard]] NodeItem* Node(const std::string& name) const;

    /// @return The name of the single selected node; no value if none or something else is selected.
    [[nodiscard]] std::optional<std::string> SelectedComponent() const;

    /// @return The index of the single selected connection; no value if none or something else is selected.
    [[nodiscard]] std::optional<std::size_t> SelectedConnection() const;

    /// @return The names of all selected nodes, in component order.
    [[nodiscard]] std::vector<std::string> SelectedComponents() const;

    /// @return The indices of all selected connections, in document order.
    [[nodiscard]] std::vector<std::size_t> SelectedConnections() const;

    /**
     * @brief Selects a single node, or nothing.
     * @param name The component name; empty to clear the selection.
     */
    void SelectComponent(const std::string& name);

    /**
     * @brief Selects a single connection.
     * @param index Index into ssp::SsdDocument::connections.
     */
    void SelectConnection(std::size_t index);

    /// @brief Selects every node and connection.
    void SelectAll();

    /**
     * @brief Selects the next or previous node and gives it the keyboard focus within the scene, which draws it with a
     * focus ring while the canvas has the focus. Nodes are in reading order of a data flow: from left to
     * right, then from top to bottom, wrapping around. The start is the node with the focus, else the first selected
     * node; without either, the first or last node.
     * @param forward True for the next node (Tab), false for the previous one (Shift+Tab).
     * @return The node; nullptr if there are no nodes.
     */
    NodeItem* FocusNextNode(bool forward);

    /// @return Whether a connection is being dragged.
    [[nodiscard]] bool IsConnecting() const { return drag_.has_value(); }

   signals:
    /**
     * @brief Nodes were dragged to new places (one request per drag).
     * @param positions The new top-left corners on the canvas of the moved nodes.
     * @param sizes The drawn sizes of the moved nodes.
     */
    void NodesMoved(const vecosim::gui::CanvasPositions& positions, const vecosim::gui::CanvasSizes& sizes);

    /**
     * @brief A connection was dropped on a possible end.
     * @param from The output.
     * @param to The input; the visualizer's free input for a drop on the visualizer.
     */
    void ConnectRequested(const vecosim::cosim::PortRef& from, const vecosim::cosim::PortRef& to);

    /**
     * @brief A message for the status bar, e.g. why a connection cannot end at the hovered port.
     * @param message The message; empty to clear it.
     */
    void StatusMessage(const QString& message);

    /**
     * @brief The context menu was requested.
     * @param target What it was requested on.
     * @param screen_position Where to open the menu, in screen coordinates.
     * @param scene_position The position in scene coordinates.
     */
    void ContextMenuRequested(const vecosim::gui::CanvasTarget& target, const QPoint& screen_position, const QPointF& scene_position);

   protected:
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;
    bool event(QEvent* event) override;

   private:
    /// A connection being dragged from a port.
    struct ConnectionDrag {
        cosim::PortRef start;                                        ///< The port it was started at.
        ssp::PortDirection direction = ssp::PortDirection::kOutput;  ///< That port's direction.
        QPointF anchor;                                              ///< That port's handle, in scene coordinates.
        QGraphicsPathItem* preview = nullptr;                        ///< The line drawn to the mouse; owned by the scene.
        std::map<QGraphicsItem*, std::string> refused;               ///< Ends that are not possible, with the reason.
    };

    /// A possible end of a dragged connection under the mouse.
    struct DropTarget {
        QGraphicsItem* item = nullptr;  ///< The port row or node.
        cosim::PortRef port;            ///< The port the connection would end at.
    };

    [[nodiscard]] PortItem* PortHandleAt(const QPointF& position) const;
    [[nodiscard]] std::optional<DropTarget> TargetAt(const ConnectionDrag& drag, const QPointF& position) const;
    [[nodiscard]] std::optional<cosim::PortRef> BodyTarget(const ConnectionDrag& drag, const NodeItem& node) const;
    [[nodiscard]] static std::pair<cosim::PortRef, cosim::PortRef> Oriented(const ConnectionDrag& drag, const cosim::PortRef& end);
    void StartConnection(const PortItem& port);
    void UpdateConnection(const QPointF& position);
    void FinishConnection(const QPointF& position);
    void EndConnectionDrag();
    void UpdateConnectionPaths();
    void Rebuild();

    bool editable_ = false;
    ssp::SsdDocument document_;  ///< The system shown, for rebuilding and for checking connections.
    editor::InterfaceMap interfaces_;
    std::vector<editor::SystemProblem> problems_;
    editor::CanvasMapping mapping_;
    bool shown_ = false;                              ///< Whether a system is shown.
    std::optional<ConnectionDrag> drag_;              ///< The connection being dragged.
    std::map<std::string, QPointF> press_positions_;  ///< Node positions at the press that may start a node drag.
    bool pointer_moved_ = false;                      ///< Whether the pointer moved on the screen since that press.
    std::vector<NodeItem*> nodes_;                    ///< Owned by the scene.
    std::vector<ConnectionItem*> connections_;        ///< Owned by the scene.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SYSTEM_SCENE_H_
