// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_COLLAPSIBLE_SECTION_H_
#define VECOSIM_GUI_COLLAPSIBLE_SECTION_H_

#include <QWidget>

class QHBoxLayout;
class QToolButton;

namespace vecosim::gui {

/**
 * @brief A section of the left menu that the user can fold away: a header with a disclosure arrow and its title, and
 * the content below it.
 *
 * Qt Widgets has no collapsible section (QToolBox shows only one page at a time), so the header is a flat QToolButton
 * with an arrow, drawn by the platform style without style sheets. Collapsed sections hide their content.
 * The section is collapsed when created. A long title is elided in the header, with the full title as its tooltip, so
 * that the section never gets wider than the menu.
 */
class CollapsibleSection : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates a collapsed section.
     * @param title Title in the header.
     * @param parent Optional Qt parent.
     */
    explicit CollapsibleSection(const QString& title, QWidget* parent = nullptr);

    /// @return The widget to put the controls of the section into; shown while the section is expanded.
    [[nodiscard]] QWidget* Content() const { return content_; }

    /// @return The full title; the header may show it elided.
    [[nodiscard]] QString Title() const;

    /**
     * @brief Indents the header, e.g. of a section nested in another; the content stays in line with the other sections.
     * @param indent The indentation in pixels.
     */
    void SetHeaderIndent(int indent);

    /// @return True while the content is shown.
    [[nodiscard]] bool IsExpanded() const;

    /**
     * @brief Shows or hides the content, as a click on the header does.
     * @param expanded True to show it.
     */
    void SetExpanded(bool expanded);

   private:
    QToolButton* header_;
    QHBoxLayout* header_row_;  ///< Holds the header; owned by the section's layout.
    QWidget* content_;
    QString title_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_COLLAPSIBLE_SECTION_H_
