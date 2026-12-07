// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SIDEBAR_FORM_H_
#define VECOSIM_GUI_SIDEBAR_FORM_H_

#include <cstdint>

#include <QString>

class QAbstractButton;
class QComboBox;
class QGridLayout;
class QLabel;
class QWidget;

/**
 * @brief The form layout shared by every section of the left menu of the Visualization tab.
 *
 * Every section is a grid of two columns: right-aligned labels in a label column of the same width in all sections, and
 * the fields in the second column, which takes the rest of the menu's width. So the check boxes, radio buttons and
 * combo boxes of all sections line up in one column, and combo boxes have the same width. The spacing comes from
 * design_tokens. The menu is at least SidebarWidth() wide and wide enough for its fixed texts; it does not grow with
 * names: labels wrap, combo boxes, stream names and section titles elide, and the menu scrolls only vertically
 * (MenuScrollArea).
 */
namespace vecosim::gui::sidebar_form {

/// The columns of a form.
enum Column : std::uint8_t {
    kLabelColumn = 0,  ///< Right-aligned labels, e.g. "Lighting:".
    kFieldColumn = 1,  ///< The controls.
};

/**
 * @brief The minimum width of the left menu's content; the menu is wider if its fixed texts need it.
 * @param widget A widget whose font gives the width.
 * @return The width in pixels.
 */
int SidebarWidth(const QWidget& widget);

/**
 * @brief The width of the label column of every section.
 * @param widget A widget whose font gives the width.
 * @return The width in pixels.
 */
int LabelColumnWidth(const QWidget& widget);

/**
 * @brief Creates the form grid of a section: the label column of LabelColumnWidth(), the stretching field column, the
 * spacing of the design tokens and no side margins (the menu has them).
 * @param parent The widget the grid lays out.
 * @return The grid, owned by the parent.
 */
QGridLayout* CreateForm(QWidget* parent);

/**
 * @brief Creates a grid that lines up with the form around it, e.g. controls below a radio button that are shown only
 * with it: the same columns, no margins. Add it to a widget that spans both columns of the outer form.
 * @param parent The widget the grid lays out.
 * @return The grid, owned by the parent.
 */
QGridLayout* CreateNestedForm(QWidget* parent);

/**
 * @brief Creates a row label: right-aligned, as wide as the label column, wrapping text that does not fit.
 * @param text The text, e.g. "Lighting:".
 * @param parent The label's parent.
 * @return The label, owned by the parent.
 */
QLabel* Label(const QString& text, QWidget* parent);

/**
 * @brief Lets a combo box fill the field column: it takes the column's width, whatever its entries, and elides the
 * current entry if needed; the list shows the entries in full.
 * @param box The combo box.
 */
void FitToColumn(QComboBox* box);

/**
 * @brief Adds a row of a label and a field.
 * @param form The form.
 * @param row The row.
 * @param label The label's text; empty for a row that continues the one above (no label).
 * @param field The field.
 */
void AddRow(QGridLayout* form, int row, const QString& label, QWidget* field);

/**
 * @brief Lets a button with a name of any length, e.g. a stream name or a section title, shrink to the width it gets:
 * the text is elided in the middle with "…", so that its end, which tells names apart, stays visible, and is shown
 * literally ("&" marks no mnemonic); the full text is the tooltip and the accessible name, unless others are set.
 * Fixed texts, e.g. "Show occluded detections", are not elided: the menu is as wide as they need (MenuScrollArea).
 * @param button The button, e.g. a check box or a section header; keeps the text given here.
 * @param text The full text.
 */
void SetElidedText(QAbstractButton* button, const QString& text);

/**
 * @brief Tells whether a button's text is a name that SetElidedText() shortens when there is no room.
 * @param button The button.
 * @return True if SetElidedText() was called for the button.
 */
bool IsElided(const QAbstractButton& button);

}  // namespace vecosim::gui::sidebar_form

#endif  // VECOSIM_GUI_SIDEBAR_FORM_H_
