// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_LAYOUT_H_
#define VECOSIM_EDITOR_SYSTEM_LAYOUT_H_

#include <map>
#include <optional>
#include <string>

#include "ssp/ssd_document.h"

namespace vecosim::editor {

/**
 * @brief A point in canvas coordinates: x grows to the right and y grows downwards, as on screen and in Qt's graphics
 * scene. SSP coordinates have y growing upwards (CanvasPosition()).
 */
struct CanvasPoint {
    double x = 0.0;  ///< Right.
    double y = 0.0;  ///< Down.

    friend bool operator==(const CanvasPoint& lhs, const CanvasPoint& rhs) { return lhs.x == rhs.x && lhs.y == rhs.y; }

    friend bool operator!=(const CanvasPoint& lhs, const CanvasPoint& rhs) { return !(lhs == rhs); }
};

/// The size of a drawn node in canvas units.
struct CanvasSize {
    double width = 0.0;   ///< Width.
    double height = 0.0;  ///< Height.
};

/// Size of a node whose drawn size is not known, for AutoLayout().
inline constexpr CanvasSize kDefaultNodeSize {200.0, 100.0};

/// Horizontal gap between two columns of AutoLayout().
inline constexpr double kLayoutColumnGap = 80.0;

/// Vertical gap between two nodes of a column of AutoLayout(), and between placed and laid-out nodes.
inline constexpr double kLayoutRowGap = 40.0;

/**
 * @brief Returns the canvas position of a component's `ssd:ElementGeometry`: the top-left corner of its rectangle.
 *
 * SSP 1.0 defines (x1, y1) and (x2, y2) as the lower-left and upper-right corners in a coordinate system with x to the
 * right and **y up**; x1 > x2 or y1 > y2 means a flipped icon. The canvas has y down, so the top-left corner is
 * (min(x1, x2), -max(y1, y2)). The node's drawn size comes from its ports, not from the geometry.
 *
 * @param geometry The geometry as written.
 * @return The top-left corner, or no value if a coordinate is not a number.
 */
std::optional<CanvasPoint> CanvasPosition(const ssp::SsdGeometry& geometry);

/**
 * @brief Returns the `ssd:ElementGeometry` of a node drawn at a canvas position with a size; the inverse of
 * CanvasPosition() for unflipped geometry.
 * @param top_left Top-left corner on the canvas.
 * @param size Drawn size.
 * @return The geometry with (x1, y1) the lower-left and (x2, y2) the upper-right corner in SSP coordinates.
 */
ssp::SsdGeometry SspGeometry(const CanvasPoint& top_left, const CanvasSize& size);

/**
 * @brief The uniform scale from SSD geometry units to canvas units of one open document.
 *
 * Other tools (easySSP) draw much larger nodes with large gaps; Vecosim draws every node at its natural size, measured
 * from its text. Shown 1:1, such a layout needs a small zoom to fit and its text becomes unreadable. The canvas
 * therefore shows SSD positions multiplied by `scale`, which keeps the layout's proportions, and positions written back
 * are divided by it, so that a moved node gets coordinates that fit the other nodes of the file. Untouched nodes keep
 * their geometry text. Sizes are not scaled: nodes are always drawn at their natural size.
 */
struct CanvasMapping {
    double scale = 1.0;  ///< Canvas units per SSD unit; at most 1 (never enlarged).

    /**
     * @brief Maps a position from SSD units (y down, as CanvasPosition() returns it) to the canvas.
     * @param document_point The position in SSD units.
     * @return The position on the canvas.
     */
    [[nodiscard]] CanvasPoint ToCanvas(const CanvasPoint& document_point) const { return CanvasPoint {document_point.x * scale, document_point.y * scale}; }

    /**
     * @brief Maps a canvas position to SSD units, the inverse of ToCanvas(), for the edits of system_edits.h.
     * @param canvas_point The position on the canvas.
     * @return The position in SSD units.
     */
    [[nodiscard]] CanvasPoint ToDocument(const CanvasPoint& canvas_point) const { return CanvasPoint {canvas_point.x / scale, canvas_point.y / scale}; }

    /**
     * @brief Maps a drawn size to SSD units, so that the geometry written for a node covers the area it is drawn on.
     * @param canvas_size The drawn size.
     * @return The size in SSD units.
     */
    [[nodiscard]] CanvasSize ToDocument(const CanvasSize& canvas_size) const { return CanvasSize {canvas_size.width / scale, canvas_size.height / scale}; }
};

/// Smallest scale ChooseCanvasMapping() returns, against degenerate layouts.
inline constexpr double kMinimumCanvasScale = 0.05;

/**
 * @brief Chooses the scale of a document when it is opened: the smallest scale at which no two nodes with geometry
 * overlap at their drawn sizes, keeping kLayoutColumnGap between nodes side by side and kLayoutRowGap between nodes
 * above each other; at most 1 (a layout is never enlarged), at least kMinimumCanvasScale. Two nodes are apart if
 * they are apart horizontally or vertically. A document with fewer than two placed nodes, or one whose nodes overlap
 * already at scale 1, keeps scale 1. Deterministic.
 * @param document The system.
 * @param sizes Drawn size per component name; missing ones count as kDefaultNodeSize.
 * @return The mapping.
 */
CanvasMapping ChooseCanvasMapping(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes);

/**
 * @brief Returns the column of each component for AutoLayout(): FMUs by the length of the longest chain of
 * connections that leads to them (sources in column 0; a connection that closes a cycle is ignored), built-in nodes
 * (visualizer and trace writers) in the column after the last FMU column.
 * @param document The system.
 * @return The column per component name.
 */
std::map<std::string, int> LayoutColumns(const ssp::SsdDocument& document);

/**
 * @brief Places the components that have no usable geometry, in the columns LayoutColumns() gives them (leaving out
 * columns without such components) and, within a column, in
 * document order. Deterministic. If some components have geometry, the laid-out ones start below all of them, so they
 * never overlap.
 * @param document The system.
 * @param sizes Drawn size per component name; missing ones count as kDefaultNodeSize.
 * @param mapping The scale of the placed components' geometry.
 * @return The top-left corner on the canvas per laid-out component; components with usable geometry are not included.
 */
std::map<std::string, CanvasPoint> AutoLayout(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes, const CanvasMapping& mapping = {});

/**
 * @brief Returns the top-left corner of every component on the canvas: from its geometry (CanvasPosition(), mapped
 * with @p mapping), else from AutoLayout().
 * @param document The system.
 * @param sizes Drawn size per component name.
 * @param mapping The scale of the geometry.
 * @return The position per component name.
 */
std::map<std::string, CanvasPoint> NodePositions(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes, const CanvasMapping& mapping = {});

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_LAYOUT_H_
