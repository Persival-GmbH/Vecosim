// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_DESIGN_TOKENS_H_
#define VECOSIM_GUI_DESIGN_TOKENS_H_

#include <QColor>
#include <QPalette>

#include "report/report.h"

/**
 * @brief The central design tokens of Vecosim's custom-drawn areas, e.g. the orchestration canvas.
 *
 * Custom-drawn areas take every color from the system palette, except the few semantic colors the palette lacks
 * (error, warning), which are defined here once, each with a value for light and one for dark palettes. Sizes are in
 * device-independent pixels at zoom 1. This is the only place in the GUI with hard-coded colors.
 */
namespace vecosim::gui::design_tokens {

inline constexpr qreal kSpacing = 8.0;              ///< Default gap between drawn elements.
inline constexpr qreal kCornerRadius = 6.0;         ///< Corner radius of nodes.
inline constexpr qreal kPortRadius = 4.5;           ///< Radius of a port handle.
inline constexpr qreal kPortRowHeight = 22.0;       ///< Height of one port row of a node.
inline constexpr qreal kNodeMinimumWidth = 180.0;   ///< Smallest width of a node.
inline constexpr qreal kBorderWidth = 1.0;          ///< Width of a node's border.
inline constexpr qreal kSelectedBorderWidth = 2.5;  ///< Width of a selected node's border and of a selected connection.
inline constexpr qreal kConnectionWidth = 1.5;      ///< Width of a connection line.
inline constexpr qreal kConnectionHitWidth = 8.0;   ///< Width around a connection line that selects it.
inline constexpr qreal kBadgeRadius = 8.0;          ///< Radius of a problem badge.
inline constexpr qreal kGridSpacing = 24.0;         ///< Distance of the canvas grid points.
inline constexpr qreal kGridPointSize = 1.5;        ///< Diameter of a canvas grid point.
inline constexpr qreal kDimmedAlpha = 0.6;          ///< Opacity of the window color over an item that a dragged connection cannot end at.
inline constexpr qreal kPortHitRadius = 10.0;       ///< Distance from a port handle within which a press starts a connection.
inline constexpr qreal kFocusRingOffset = 4.0;      ///< Distance of the keyboard focus ring outside a node's border.
inline constexpr qreal kFocusRingWidth = 1.0;       ///< Width of the keyboard focus ring (dashed, in the palette's highlight).
inline constexpr qreal kSmallFontScale = 0.85;      ///< Size of secondary text (message types, rates) relative to the font.

// The left menu of the Visualization tab: one width, one form layout for every section.
inline constexpr int kSidebarWidthCharacters = 43;  ///< Minimum width of the left menu's content, in average characters of the font.
inline constexpr int kSidebarLabelCharacters = 14;  ///< Width of the label column of every section, in average characters.
inline constexpr int kFormColumnSpacing = 8;        ///< Gap between the label and the field column, in pixels.
inline constexpr int kFormRowSpacing = 6;           ///< Gap between two rows of a form, in pixels.
inline constexpr int kFormSectionMargin = 6;        ///< Space above and below the rows of a section, in pixels.
inline constexpr int kComboMinimumCharacters = 6;   ///< A combo box of the left menu shrinks to this many characters, eliding its text.

/**
 * @brief Tells whether a palette is dark, i.e. its window color is darker than its window text.
 * @param palette The palette.
 * @return True for dark palettes.
 */
bool IsDark(const QPalette& palette);

/**
 * @brief Mixes two colors.
 * @param from The first color.
 * @param to The second color.
 * @param amount 0 gives from, 1 gives to.
 * @return The mixed, opaque color.
 */
QColor Mix(const QColor& from, const QColor& to, qreal amount);

/**
 * @brief Returns the border color of drawn elements (nodes): the palette's text mixed into its base, so it contrasts
 * with the base and the window color in light and dark palettes, whatever the style's mid and dark roles are.
 * @param palette The palette.
 * @return The color.
 */
QColor BorderColor(const QPalette& palette);

/**
 * @brief Returns the fill of a node's header: its base with a little text mixed in, so the header stands out from the
 * body in light and dark palettes.
 * @param palette The palette.
 * @return The color.
 */
QColor HeaderColor(const QPalette& palette);

/**
 * @brief Returns the color of the canvas grid points: the window color with some window text mixed in.
 * @param palette The palette.
 * @return The color.
 */
QColor GridColor(const QPalette& palette);

/**
 * @brief Returns the color of Errors, readable on the palette's base and window colors.
 * @param palette The palette.
 * @return The color for light or dark palettes.
 */
QColor ErrorColor(const QPalette& palette);

/**
 * @brief Returns the color of Warnings, readable on the palette's base and window colors.
 * @param palette The palette.
 * @return The color for light or dark palettes.
 */
QColor WarningColor(const QPalette& palette);

/**
 * @brief Returns the color of a severity: ErrorColor(), WarningColor(), and the palette's highlight for Infos.
 * @param palette The palette.
 * @param severity The severity.
 * @return The color.
 */
QColor SeverityColor(const QPalette& palette, report::Severity severity);

}  // namespace vecosim::gui::design_tokens

#endif  // VECOSIM_GUI_DESIGN_TOKENS_H_
